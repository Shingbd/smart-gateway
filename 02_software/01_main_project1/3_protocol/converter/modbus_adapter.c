#include "modbus_adapter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <errno.h>

// 内部函数声明
static modbus_device_config_t* find_device_config(modbus_adapter_context_t* ctx, uint32_t device_id);

// Modbus适配器初始化
conversion_result_t modbus_adapter_init(modbus_adapter_context_t* ctx,
                                       protocol_converter_t* converter,
                                       const char* serial_device,
                                       int baud_rate,
                                       char parity,
                                       int data_bits,
                                       int stop_bits) {
    if (!ctx || !converter || !serial_device) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    memset(ctx, 0, sizeof(modbus_adapter_context_t));

    ctx->converter = converter;
    ctx->connected = false;
    ctx->initialized = false;

    // 保存串口配置
    strncpy(ctx->serial_device, serial_device, sizeof(ctx->serial_device) - 1);
    ctx->serial_device[sizeof(ctx->serial_device) - 1] = '\0';
    ctx->baud_rate = baud_rate;
    ctx->parity = parity;
    ctx->data_bits = data_bits;
    ctx->stop_bits = stop_bits;

    // 初始化互斥锁
    if (pthread_mutex_init(&ctx->mutex, NULL) != 0) {
        printf("[MODBUS_ADAPTER] 互斥锁初始化失败\n");
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    // 创建Modbus RTU上下文
    ctx->modbus_ctx = modbus_new_rtu(serial_device, baud_rate, parity, data_bits, stop_bits);
    if (!ctx->modbus_ctx) {
        printf("[MODBUS_ADAPTER] Modbus RTU上下文创建失败: %s\n", modbus_strerror(errno));
        pthread_mutex_destroy(&ctx->mutex);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    // 设置响应超时
    modbus_set_response_timeout(ctx->modbus_ctx, 1, 0);

    // 注册转换函数到转换器
    converter->to_unified[PROTOCOL_MODBUS] = modbus_to_unified;
    converter->from_unified[PROTOCOL_MODBUS] = unified_to_modbus;

    ctx->initialized = true;
    printf("[MODBUS_ADAPTER] Modbus适配器初始化成功: %s, %d baud\n", serial_device, baud_rate);
    return CONVERT_SUCCESS;
}

// 清理Modbus适配器
void modbus_adapter_cleanup(modbus_adapter_context_t* ctx) {
    if (!ctx) return;

    pthread_mutex_lock(&ctx->mutex);

    // 断开连接
    if (ctx->connected && ctx->modbus_ctx) {
        modbus_close(ctx->modbus_ctx);
        ctx->connected = false;
    }

    // 释放Modbus上下文
    if (ctx->modbus_ctx) {
        modbus_free(ctx->modbus_ctx);
        ctx->modbus_ctx = NULL;
    }

    // 释放设备配置
    if (ctx->device_configs) {
        free(ctx->device_configs);
        ctx->device_configs = NULL;
    }
    ctx->config_count = 0;

    pthread_mutex_unlock(&ctx->mutex);
    pthread_mutex_destroy(&ctx->mutex);

    ctx->initialized = false;
    printf("[MODBUS_ADAPTER] Modbus适配器已清理\n");
}

// 连接Modbus设备
conversion_result_t modbus_adapter_connect(modbus_adapter_context_t* ctx) {
    if (!ctx || !ctx->initialized || !ctx->modbus_ctx) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&ctx->mutex);

    if (ctx->connected) {
        pthread_mutex_unlock(&ctx->mutex);
        return CONVERT_SUCCESS; // 已连接
    }

    if (modbus_connect(ctx->modbus_ctx) == -1) {
        printf("[MODBUS_ADAPTER] Modbus连接失败: %s\n", modbus_strerror(errno));
        pthread_mutex_unlock(&ctx->mutex);
        return CONVERT_ERROR_TIMEOUT;
    }

    ctx->connected = true;
    pthread_mutex_unlock(&ctx->mutex);

    printf("[MODBUS_ADAPTER] Modbus连接成功\n");
    return CONVERT_SUCCESS;
}

// 断开Modbus连接
void modbus_adapter_disconnect(modbus_adapter_context_t* ctx) {
    if (!ctx || !ctx->initialized) return;

    pthread_mutex_lock(&ctx->mutex);

    if (ctx->connected && ctx->modbus_ctx) {
        modbus_close(ctx->modbus_ctx);
        ctx->connected = false;
        printf("[MODBUS_ADAPTER] Modbus连接已断开\n");
    }

    pthread_mutex_unlock(&ctx->mutex);
}

// 检查连接状态
bool modbus_adapter_is_connected(modbus_adapter_context_t* ctx) {
    if (!ctx || !ctx->initialized) return false;

    pthread_mutex_lock(&ctx->mutex);
    bool connected = ctx->connected;
    pthread_mutex_unlock(&ctx->mutex);

    return connected;
}

// 添加Modbus设备
conversion_result_t modbus_adapter_add_device(modbus_adapter_context_t* ctx,
                                             uint32_t device_id,
                                             uint8_t slave_id,
                                             modbus_register_type_t reg_type,
                                             uint16_t start_address,
                                             uint16_t register_count,
                                             device_type_t device_type,
                                             float scale_factor,
                                             float offset,
                                             int poll_interval) {
    if (!ctx || !ctx->initialized) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&ctx->mutex);

    // 检查设备是否已存在
    if (find_device_config(ctx, device_id) != NULL) {
        pthread_mutex_unlock(&ctx->mutex);
        return CONVERT_ERROR_DATA_FORMAT; // 设备已存在
    }

    // 扩展设备配置数组
    modbus_device_config_t* new_configs = realloc(ctx->device_configs,
                                                 (ctx->config_count + 1) * sizeof(modbus_device_config_t));
    if (!new_configs) {
        pthread_mutex_unlock(&ctx->mutex);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    ctx->device_configs = new_configs;

    // 添加新设备配置
    modbus_device_config_t* config = &ctx->device_configs[ctx->config_count];
    config->device_id = device_id;
    config->slave_id = slave_id;
    config->reg_type = reg_type;
    config->start_address = start_address;
    config->register_count = register_count;
    config->device_type = device_type;
    config->scale_factor = scale_factor;
    config->offset = offset;
    config->poll_interval = poll_interval;
    config->enabled = true;

    ctx->config_count++;

    pthread_mutex_unlock(&ctx->mutex);

    // 添加设备映射到转换器
    char address_str[32];
    modbus_address_to_string(start_address, reg_type, address_str, sizeof(address_str));
    converter_add_device_mapping(ctx->converter, device_id, PROTOCOL_MODBUS, address_str, true);

    printf("[MODBUS_ADAPTER] 添加Modbus设备: ID=%u, 从站=%u, 地址=%u, 类型=%s\n",
           device_id, slave_id, start_address, modbus_register_type_to_string(reg_type));
    return CONVERT_SUCCESS;
}

// 查找设备配置
static modbus_device_config_t* find_device_config(modbus_adapter_context_t* ctx, uint32_t device_id) {
    for (size_t i = 0; i < ctx->config_count; i++) {
        if (ctx->device_configs[i].device_id == device_id) {
            return &ctx->device_configs[i];
        }
    }
    return NULL;
}

// Modbus协议转统一格式
conversion_result_t modbus_to_unified(const protocol_raw_data_t* raw_data,
                                     unified_device_data_t* unified_data) {
    if (!raw_data || !unified_data || raw_data->protocol != PROTOCOL_MODBUS) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    // 初始化统一数据结构
    memset(unified_data, 0, sizeof(unified_device_data_t));
    unified_data->src_protocol = PROTOCOL_MODBUS;
    unified_data->timestamp = raw_data->timestamp;
    unified_data->direction = DATA_DIR_INGRESS;
    unified_data->quality = DATA_QUALITY_GOOD;

    // 从设备地址解析设备ID和寄存器信息
    // 地址格式: "slave_id:register_type:address"
    char address_copy[32];
    strncpy(address_copy, raw_data->device_address, sizeof(address_copy) - 1);
    address_copy[sizeof(address_copy) - 1] = '\0';

    uint8_t slave_id = 0;
    modbus_register_type_t reg_type = MODBUS_HOLDING_REGISTER;

    char* token = strtok(address_copy, ":");
    if (token) {
        slave_id = (uint8_t)strtoul(token, NULL, 10);
        token = strtok(NULL, ":");
        if (token) {
            if (strcmp(token, "coil") == 0) reg_type = MODBUS_COIL;
            else if (strcmp(token, "discrete") == 0) reg_type = MODBUS_DISCRETE;
            else if (strcmp(token, "holding") == 0) reg_type = MODBUS_HOLDING_REGISTER;
            else if (strcmp(token, "input") == 0) reg_type = MODBUS_INPUT_REGISTER;

            token = strtok(NULL, ":");
            if (token) {
                // 地址解析，这里暂时不使用
                (void)token; // 避免未使用变量警告
            }
        }
    }

    // 这里应该根据实际业务逻辑查找对应的设备ID
    // 暂时使用从站ID作为设备ID
    unified_data->device_id = slave_id;

    // 解析原始数据
    uint16_t* registers = (uint16_t*)raw_data->raw_data;
    size_t register_count = raw_data->data_size / sizeof(uint16_t);

    if (register_count == 0) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    // 根据寄存器类型和数量转换数据
    switch (reg_type) {
        case MODBUS_COIL:
        case MODBUS_DISCRETE:
            // 位数据 - 转换为开关设备
            unified_data->device_type = DEVICE_TYPE_SWITCH;
            if (register_count > 0) {
                unified_data->data.switch_data.state = (registers[0] & 0x01) != 0;
            }
            break;

        case MODBUS_HOLDING_REGISTER:
        case MODBUS_INPUT_REGISTER:
            // 寄存器数据 - 根据数值范围判断设备类型
            if (register_count >= 1) {
                float value = registers[0] * 1.0f; // 简单转换，实际应该使用配置的缩放因子

                if (value >= 0 && value <= 1) {
                    // 0-1范围，可能是开关
                    unified_data->device_type = DEVICE_TYPE_SWITCH;
                    unified_data->data.switch_data.state = (value > 0.5f);
                } else if (value >= -50 && value <= 200) {
                    // 合理的传感器数值范围
                    unified_data->device_type = DEVICE_TYPE_NUMBER;
                    unified_data->data.number_data.value = value;
                    strcpy(unified_data->data.number_data.unit, "°C");
                } else {
                    // 其他数值
                    unified_data->device_type = DEVICE_TYPE_NUMBER;
                    unified_data->data.number_data.value = value;
                }
            }
            break;
    }

    printf("[MODBUS_ADAPTER] Modbus->统一: 设备=%u, 值=%s\n",
           unified_data->device_id, raw_data->device_address);

    return CONVERT_SUCCESS;
}

// 统一格式转Modbus协议
conversion_result_t unified_to_modbus(const unified_device_data_t* unified_data,
                                     protocol_raw_data_t* raw_data) {
    if (!unified_data || !raw_data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    // 根据设备类型确定寄存器类型和数量
    modbus_register_type_t reg_type = MODBUS_HOLDING_REGISTER;
    uint16_t register_count = 1;

    switch (unified_data->device_type) {
        case DEVICE_TYPE_SWITCH:
            // 开关设备使用线圈
            reg_type = MODBUS_COIL;
            register_count = 1;
            break;

        case DEVICE_TYPE_NUMBER:
        case DEVICE_TYPE_MODE:
            // 数值和模式设备使用保持寄存器
            reg_type = MODBUS_HOLDING_REGISTER;
            register_count = 1;
            break;

        case DEVICE_TYPE_SENSOR:
            // 传感器可能需要多个寄存器
            reg_type = MODBUS_INPUT_REGISTER;
            register_count = 4; // 温度、湿度、气压、光照
            break;

        default:
            return CONVERT_ERROR_DATA_FORMAT;
    }

    // 分配寄存器数据
    uint16_t* registers = malloc(register_count * sizeof(uint16_t));
    if (!registers) {
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    // 根据设备类型填充寄存器数据
    switch (unified_data->device_type) {
        case DEVICE_TYPE_SWITCH:
            registers[0] = unified_data->data.switch_data.state ? 1 : 0;
            break;

        case DEVICE_TYPE_NUMBER:
            registers[0] = (uint16_t)unified_data->data.number_data.value;
            break;

        case DEVICE_TYPE_MODE:
            registers[0] = unified_data->data.mode_data.mode;
            break;

        case DEVICE_TYPE_SENSOR:
            // 将传感器数据打包到寄存器
            registers[0] = (uint16_t)(unified_data->data.sensor_data.temperature * 10);
            registers[1] = (uint16_t)(unified_data->data.sensor_data.humidity * 10);
            registers[2] = (uint16_t)unified_data->data.sensor_data.pressure;
            registers[3] = (uint16_t)(unified_data->data.sensor_data.luminosity / 10);
            break;

        default:
            free(registers);
            return CONVERT_ERROR_DATA_FORMAT;
    }

    // 设置原始数据结构
    raw_data->protocol = PROTOCOL_MODBUS;
    raw_data->raw_data = registers;
    raw_data->data_size = register_count * sizeof(uint16_t);
    raw_data->timestamp = unified_data->timestamp;

    // 生成设备地址字符串
    char address_str[32];
    snprintf(address_str, sizeof(address_str), "%u:%s:%u",
             unified_data->device_id,
             modbus_register_type_to_string(reg_type),
             0); // 起始地址，实际应该从配置中获取

    strncpy(raw_data->device_address, address_str, sizeof(raw_data->device_address) - 1);
    raw_data->device_address[sizeof(raw_data->device_address) - 1] = '\0';

    printf("[MODBUS_ADAPTER] 统一->Modbus: 设备=%u, 地址=%s, 寄存器数=%u\n",
           unified_data->device_id, address_str, register_count);

    return CONVERT_SUCCESS;
}

// 读取Modbus设备数据
conversion_result_t modbus_adapter_read_device(modbus_adapter_context_t* ctx,
                                              uint32_t device_id,
                                              unified_device_data_t* data) {
    if (!ctx || !ctx->initialized || !data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    if (!ctx->connected) {
        return CONVERT_ERROR_TIMEOUT;
    }

    pthread_mutex_lock(&ctx->mutex);

    modbus_device_config_t* config = find_device_config(ctx, device_id);
    if (!config) {
        pthread_mutex_unlock(&ctx->mutex);
        return CONVERT_ERROR_DEVICE_NOT_FOUND;
    }

    // 分配寄存器缓冲区
    uint16_t* registers = malloc(config->register_count * sizeof(uint16_t));
    if (!registers) {
        pthread_mutex_unlock(&ctx->mutex);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    // 设置从站地址
    modbus_set_slave(ctx->modbus_ctx, config->slave_id);

    // 读取寄存器
    int read_count = 0;
    conversion_result_t result = CONVERT_SUCCESS;

    switch (config->reg_type) {
        case MODBUS_COIL:
            read_count = modbus_read_bits(ctx->modbus_ctx, config->start_address,
                                        config->register_count, (uint8_t*)registers);
            break;

        case MODBUS_DISCRETE:
            read_count = modbus_read_input_bits(ctx->modbus_ctx, config->start_address,
                                              config->register_count, (uint8_t*)registers);
            break;

        case MODBUS_HOLDING_REGISTER:
            read_count = modbus_read_registers(ctx->modbus_ctx, config->start_address,
                                             config->register_count, registers);
            break;

        case MODBUS_INPUT_REGISTER:
            read_count = modbus_read_input_registers(ctx->modbus_ctx, config->start_address,
                                                   config->register_count, registers);
            break;
    }

    if (read_count != config->register_count) {
        printf("[MODBUS_ADAPTER] 读取失败: %s\n", modbus_strerror(errno));
        result = CONVERT_ERROR_TIMEOUT;
    } else {
        // 转换为统一数据格式
        protocol_raw_data_t raw_data;
        raw_data.protocol = PROTOCOL_MODBUS;
        raw_data.raw_data = registers;
        raw_data.data_size = read_count * sizeof(uint16_t);
        raw_data.timestamp = time(NULL);
        snprintf(raw_data.device_address, sizeof(raw_data.device_address),
                "%u:%s:%u", config->slave_id,
                modbus_register_type_to_string(config->reg_type),
                config->start_address);

        result = modbus_to_unified(&raw_data, data);

        if (result == CONVERT_SUCCESS) {
            // 应用缩放和偏移
            if (data->device_type == DEVICE_TYPE_NUMBER) {
                data->data.number_data.value = data->data.number_data.value * config->scale_factor + config->offset;
            }
        }
    }

    free(registers);
    pthread_mutex_unlock(&ctx->mutex);

    return result;
}

// 写入Modbus设备数据
conversion_result_t modbus_adapter_write_device(modbus_adapter_context_t* ctx,
                                               uint32_t device_id,
                                               const unified_device_data_t* data) {
    if (!ctx || !ctx->initialized || !data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    if (!ctx->connected) {
        return CONVERT_ERROR_TIMEOUT;
    }

    pthread_mutex_lock(&ctx->mutex);

    modbus_device_config_t* config = find_device_config(ctx, device_id);
    if (!config) {
        pthread_mutex_unlock(&ctx->mutex);
        return CONVERT_ERROR_DEVICE_NOT_FOUND;
    }

    // 转换为Modbus格式
    protocol_raw_data_t raw_data;
    conversion_result_t result = unified_to_modbus(data, &raw_data);

    if (result == CONVERT_SUCCESS) {
        uint16_t* registers = (uint16_t*)raw_data.raw_data;
        uint16_t register_count = raw_data.data_size / sizeof(uint16_t);

        // 设置从站地址
        modbus_set_slave(ctx->modbus_ctx, config->slave_id);

        // 写入寄存器
        int write_count = 0;

        switch (config->reg_type) {
            case MODBUS_COIL:
                write_count = modbus_write_bit(ctx->modbus_ctx, config->start_address,
                                             registers[0] & 0x01);
                break;

            case MODBUS_HOLDING_REGISTER:
                if (register_count == 1) {
                    write_count = modbus_write_register(ctx->modbus_ctx, config->start_address,
                                                      registers[0]);
                } else {
                    write_count = modbus_write_registers(ctx->modbus_ctx, config->start_address,
                                                        register_count, registers);
                }
                break;

            default:
                printf("[MODBUS_ADAPTER] 不支持的写入类型: %s\n",
                       modbus_register_type_to_string(config->reg_type));
                result = CONVERT_ERROR_PERMISSION_DENIED;
                break;
        }

        if (write_count < 0) {
            printf("[MODBUS_ADAPTER] 写入失败: %s\n", modbus_strerror(errno));
            result = CONVERT_ERROR_TIMEOUT;
        } else {
            printf("[MODBUS_ADAPTER] 写入成功: 设备=%u, 寄存器数=%d\n", device_id, write_count);
        }

        free(registers);
    }

    pthread_mutex_unlock(&ctx->mutex);
    return result;
}

// 轮询所有设备
conversion_result_t modbus_adapter_poll_all_devices(modbus_adapter_context_t* ctx) {
    if (!ctx || !ctx->initialized) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    if (!ctx->connected) {
        return CONVERT_ERROR_TIMEOUT;
    }

    conversion_result_t overall_result = CONVERT_SUCCESS;

    pthread_mutex_lock(&ctx->mutex);

    for (size_t i = 0; i < ctx->config_count; i++) {
        modbus_device_config_t* config = &ctx->device_configs[i];
        if (!config->enabled) continue;

        // 读取设备数据
        unified_device_data_t device_data;
        conversion_result_t result = modbus_adapter_read_device(ctx, config->device_id, &device_data);

        if (result == CONVERT_SUCCESS) {
            // 发送到协议转换器进行自动路由
            converter_auto_route(ctx->converter, &device_data);
        } else {
            printf("[MODBUS_ADAPTER] 轮询设备%u失败\n", config->device_id);
            overall_result = result;
        }

        // 短暂延时避免过快的轮询
        usleep(10000); // 10ms
    }

    pthread_mutex_unlock(&ctx->mutex);
    return overall_result;
}

// 轮询线程
void* modbus_adapter_poll_thread(void* arg) {
    modbus_adapter_context_t* ctx = (modbus_adapter_context_t*)arg;
    if (!ctx || !ctx->initialized) {
        return NULL;
    }

    printf("[MODBUS_ADAPTER] 轮询线程启动\n");

    while (ctx->initialized && ctx->connected) {
        // 轮询所有设备
        modbus_adapter_poll_all_devices(ctx);

        // 休眠一段时间
        sleep(1); // 1秒轮询间隔
    }

    printf("[MODBUS_ADAPTER] 轮询线程退出\n");
    return NULL;
}

// 工具函数实现
const char* modbus_register_type_to_string(modbus_register_type_t type) {
    switch (type) {
        case MODBUS_COIL: return "coil";
        case MODBUS_DISCRETE: return "discrete";
        case MODBUS_HOLDING_REGISTER: return "holding";
        case MODBUS_INPUT_REGISTER: return "input";
        default: return "unknown";
    }
}

conversion_result_t modbus_address_to_string(uint16_t address, modbus_register_type_t type,
                                           char* str, size_t str_size) {
    if (!str || str_size == 0) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    snprintf(str, str_size, "%u:%s", address, modbus_register_type_to_string(type));
    return CONVERT_SUCCESS;
}

// 转换为浮点数
conversion_result_t convert_to_float(const uint16_t* registers, size_t count,
                                   float scale, float offset, float* result) {
    if (!registers || !result || count == 0) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    *result = ((float)registers[0]) * scale + offset;
    return CONVERT_SUCCESS;
}

// 从浮点数转换
conversion_result_t convert_from_float(float value, float scale, float offset,
                                     uint16_t* registers, size_t* count) {
    if (!registers || !count) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    registers[0] = (uint16_t)((value - offset) / scale);
    *count = 1;
    return CONVERT_SUCCESS;
}