#include "unified_converter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <assert.h>

// 内部函数声明
static conversion_result_t apply_conversion_rule(const unified_device_data_t* src,
                                                unified_device_data_t* dst,
                                                const conversion_rule_t* rule);

static conversion_result_t find_device_mappings_by_id(protocol_converter_t* converter,
                                                     uint32_t unified_id,
                                                     device_mapping_t** mappings,
                                                     size_t* count);

// 协议转换器创建
conversion_result_t protocol_converter_create(protocol_converter_t** converter) {
    if (!converter) return CONVERT_ERROR_DATA_FORMAT;

    protocol_converter_t* conv = malloc(sizeof(protocol_converter_t));
    if (!conv) return CONVERT_ERROR_DATA_FORMAT;

    // 初始化结构体
    memset(conv, 0, sizeof(protocol_converter_t));

    // 初始化互斥锁
    if (pthread_mutex_init(&conv->mutex, NULL) != 0) {
        free(conv);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    // 设置启动时间
    conv->stats.start_time = time(NULL);

    *converter = conv;
    printf("[CONVERTER] 协议转换器创建成功\n");
    return CONVERT_SUCCESS;
}

// 协议转换器销毁
void protocol_converter_destroy(protocol_converter_t* converter) {
    if (!converter) return;

    pthread_mutex_lock(&converter->mutex);

    // 释放设备映射
    if (converter->device_mappings) {
        free(converter->device_mappings);
    }

    // 释放转换规则
    if (converter->conversion_rules) {
        free(converter->conversion_rules);
    }

    pthread_mutex_unlock(&converter->mutex);

    // 销毁互斥锁
    pthread_mutex_destroy(&converter->mutex);

    free(converter);
    printf("[CONVERTER] 协议转换器已销毁\n");
}

// 添加设备映射
conversion_result_t converter_add_device_mapping(protocol_converter_t* converter,
                                                uint32_t unified_id,
                                                protocol_type_t protocol,
                                                const char* protocol_address,
                                                bool is_primary) {
    if (!converter || !protocol_address || protocol >= PROTOCOL_MAX) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&converter->mutex);

    // 检查是否已存在相同映射
    for (size_t i = 0; i < converter->mapping_count; i++) {
        device_mapping_t* mapping = &converter->device_mappings[i];
        if (mapping->unified_device_id == unified_id &&
            mapping->protocol == protocol &&
            strcmp(mapping->protocol_address, protocol_address) == 0) {
            pthread_mutex_unlock(&converter->mutex);
            return CONVERT_ERROR_DATA_FORMAT; // 已存在
        }
    }

    // 扩展映射数组
    device_mapping_t* new_mappings = realloc(converter->device_mappings,
                                           (converter->mapping_count + 1) * sizeof(device_mapping_t));
    if (!new_mappings) {
        pthread_mutex_unlock(&converter->mutex);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    converter->device_mappings = new_mappings;

    // 添加新映射
    device_mapping_t* mapping = &converter->device_mappings[converter->mapping_count];
    mapping->unified_device_id = unified_id;
    mapping->protocol = protocol;
    strncpy(mapping->protocol_address, protocol_address, sizeof(mapping->protocol_address) - 1);
    mapping->protocol_address[sizeof(mapping->protocol_address) - 1] = '\0';
    mapping->is_primary = is_primary;
    mapping->enabled = true;

    converter->mapping_count++;

    pthread_mutex_unlock(&converter->mutex);

    printf("[CONVERTER] 添加设备映射: ID=%u, 协议=%s, 地址=%s\n",
           unified_id, protocol_type_to_string(protocol), protocol_address);
    return CONVERT_SUCCESS;
}

// 查找设备映射
conversion_result_t converter_find_device_mapping(protocol_converter_t* converter,
                                                 const char* protocol_address,
                                                 protocol_type_t protocol,
                                                 device_mapping_t* mapping) {
    if (!converter || !protocol_address || !mapping || protocol >= PROTOCOL_MAX) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&converter->mutex);

    for (size_t i = 0; i < converter->mapping_count; i++) {
        device_mapping_t* m = &converter->device_mappings[i];
        if (m->protocol == protocol &&
            strcmp(m->protocol_address, protocol_address) == 0 &&
            m->enabled) {

            *mapping = *m;
            pthread_mutex_unlock(&converter->mutex);
            return CONVERT_SUCCESS;
        }
    }

    pthread_mutex_unlock(&converter->mutex);
    return CONVERT_ERROR_DEVICE_NOT_FOUND;
}

// 添加转换规则
conversion_result_t converter_add_conversion_rule(protocol_converter_t* converter,
                                                 const conversion_rule_t* rule) {
    if (!converter || !rule) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&converter->mutex);

    // 扩展规则数组
    conversion_rule_t* new_rules = realloc(converter->conversion_rules,
                                         (converter->rule_count + 1) * sizeof(conversion_rule_t));
    if (!new_rules) {
        pthread_mutex_unlock(&converter->mutex);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    converter->conversion_rules = new_rules;
    converter->conversion_rules[converter->rule_count] = *rule;
    converter->rule_count++;

    pthread_mutex_unlock(&converter->mutex);

    printf("[CONVERTER] 添加转换规则: ID=%u, %s->%s\n",
           rule->rule_id,
           protocol_type_to_string(rule->src_protocol),
           protocol_type_to_string(rule->dst_protocol));
    return CONVERT_SUCCESS;
}

// 协议数据转统一格式
conversion_result_t converter_protocol_to_unified(protocol_converter_t* converter,
                                                 const protocol_raw_data_t* raw_data,
                                                 unified_device_data_t* unified_data) {
    if (!converter || !raw_data || !unified_data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    if (raw_data->protocol >= PROTOCOL_MAX ||
        !converter->to_unified[raw_data->protocol]) {
        return CONVERT_ERROR_PROTOCOL_NOT_SUPPORTED;
    }

    pthread_mutex_lock(&converter->mutex);

    // 调用协议特定的转换函数
    conversion_result_t result = converter->to_unified[raw_data->protocol](raw_data, unified_data);

    // 更新统计信息
    converter->stats.total_conversions++;
    if (result == CONVERT_SUCCESS) {
        converter->stats.successful_conversions++;
        converter->stats.last_conversion_time = time(NULL);

        // 查找对应的设备映射
        device_mapping_t mapping;
        if (converter_find_device_mapping(converter, raw_data->device_address,
                                         raw_data->protocol, &mapping) == CONVERT_SUCCESS) {
            unified_data->device_id = mapping.unified_device_id;
        }

        // 触发数据变化回调
        if (converter->change_callback) {
            converter->change_callback(unified_data, raw_data->protocol,
                                     converter->callback_user_data);
        }
    } else {
        converter->stats.failed_conversions++;
    }

    pthread_mutex_unlock(&converter->mutex);

    return result;
}

// 统一格式转协议数据
conversion_result_t converter_unified_to_protocol(protocol_converter_t* converter,
                                                 const unified_device_data_t* unified_data,
                                                 protocol_type_t target_protocol,
                                                 protocol_raw_data_t* raw_data) {
    if (!converter || !unified_data || !raw_data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    if (target_protocol >= PROTOCOL_MAX ||
        !converter->from_unified[target_protocol]) {
        return CONVERT_ERROR_PROTOCOL_NOT_SUPPORTED;
    }

    pthread_mutex_lock(&converter->mutex);

    // 调用协议特定的转换函数
    conversion_result_t result = converter->from_unified[target_protocol](unified_data, raw_data);

    // 更新统计信息
    converter->stats.total_conversions++;
    if (result == CONVERT_SUCCESS) {
        converter->stats.successful_conversions++;
        converter->stats.last_conversion_time = time(NULL);
    } else {
        converter->stats.failed_conversions++;
    }

    pthread_mutex_unlock(&converter->mutex);

    return result;
}

// 自动路由数据到其他协议
conversion_result_t converter_auto_route(protocol_converter_t* converter,
                                        const unified_device_data_t* data) {
    if (!converter || !data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    conversion_result_t result = CONVERT_SUCCESS;

    pthread_mutex_lock(&converter->mutex);

    // 查找该设备的所有转换规则
    for (size_t i = 0; i < converter->rule_count; i++) {
        conversion_rule_t* rule = &converter->conversion_rules[i];

        if (rule->enabled &&
            rule->src_device_id == data->device_id &&
            rule->src_protocol == data->src_protocol) {

            // 创建目标数据
            unified_device_data_t target_data = *data;
            target_data.device_id = rule->dst_device_id;
            target_data.src_protocol = rule->dst_protocol;

            // 应用转换规则
            if (apply_conversion_rule(data, &target_data, rule) == CONVERT_SUCCESS) {
                // 转换为目标协议格式
                protocol_raw_data_t raw_data;
                if (converter->from_unified[rule->dst_protocol]) {
                    conversion_result_t conv_result = converter->from_unified[rule->dst_protocol](
                        &target_data, &raw_data);

                    if (conv_result != CONVERT_SUCCESS) {
                        printf("[CONVERTER] 路由失败: %s\n",
                               conversion_result_to_string(conv_result));
                        result = conv_result;
                    }
                }
            }
        }
    }

    pthread_mutex_unlock(&converter->mutex);
    return result;
}

// 设置数据变化回调
void converter_set_change_callback(protocol_converter_t* converter,
                                  data_change_callback_t callback,
                                  void* user_data) {
    if (!converter) return;

    pthread_mutex_lock(&converter->mutex);
    converter->change_callback = callback;
    converter->callback_user_data = user_data;
    pthread_mutex_unlock(&converter->mutex);
}

// 获取统计信息
void converter_get_stats(protocol_converter_t* converter, converter_stats_t* stats) {
    if (!converter || !stats) return;

    pthread_mutex_lock(&converter->mutex);
    *stats = converter->stats;
    pthread_mutex_unlock(&converter->mutex);
}

// 重置统计信息
void converter_reset_stats(protocol_converter_t* converter) {
    if (!converter) return;

    pthread_mutex_lock(&converter->mutex);
    memset(&converter->stats, 0, sizeof(converter->stats));
    converter->stats.start_time = time(NULL);
    pthread_mutex_unlock(&converter->mutex);
}

// 应用转换规则（内部函数）
static conversion_result_t apply_conversion_rule(const unified_device_data_t* src,
                                                unified_device_data_t* dst,
                                                const conversion_rule_t* rule) {
    // 根据设备类型应用不同的转换
    switch (src->device_type) {
        case DEVICE_TYPE_NUMBER:
            // 数值类型：应用缩放和偏移
            if (src->data.number_data.unit[0] != '\0') {
                dst->data.number_data.value = src->data.number_data.value * rule->scale_factor + rule->offset;
                strncpy(dst->data.number_data.unit, src->data.number_data.unit,
                       sizeof(dst->data.number_data.unit) - 1);
            }
            break;

        case DEVICE_TYPE_SWITCH:
            // 开关类型：位操作或值映射
            if (rule->bit_length > 0) {
                // 位操作逻辑（这里简化处理）
                dst->data.switch_data.state = src->data.switch_data.state;
            } else if (rule->value_mapping[0] != 0) {
                // 值映射
                dst->data.switch_data.state = (bool)rule->value_mapping[(uint8_t)src->data.switch_data.state];
            }
            break;

        case DEVICE_TYPE_MODE:
            // 模式类型：直接映射或转换
            dst->data.mode_data.mode = src->data.mode_data.mode;
            break;

        default:
            return CONVERT_ERROR_CONVERSION_FAILED;
    }

    dst->timestamp = time(NULL);
    return CONVERT_SUCCESS;
}

// 查找设备的所有映射（内部函数）
static conversion_result_t find_device_mappings_by_id(protocol_converter_t* converter,
                                                     uint32_t unified_id,
                                                     device_mapping_t** mappings,
                                                     size_t* count) {
    if (!converter || !mappings || !count) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    // 计算匹配的映射数量
    size_t match_count = 0;
    for (size_t i = 0; i < converter->mapping_count; i++) {
        if (converter->device_mappings[i].unified_device_id == unified_id &&
            converter->device_mappings[i].enabled) {
            match_count++;
        }
    }

    if (match_count == 0) {
        *mappings = NULL;
        *count = 0;
        return CONVERT_ERROR_DEVICE_NOT_FOUND;
    }

    // 分配结果数组
    device_mapping_t* results = malloc(match_count * sizeof(device_mapping_t));
    if (!results) {
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    // 复制匹配的映射
    size_t index = 0;
    for (size_t i = 0; i < converter->mapping_count; i++) {
        if (converter->device_mappings[i].unified_device_id == unified_id &&
            converter->device_mappings[i].enabled) {
            results[index++] = converter->device_mappings[i];
        }
    }

    *mappings = results;
    *count = match_count;
    return CONVERT_SUCCESS;
}

// 工具函数实现
const char* protocol_type_to_string(protocol_type_t protocol) {
    switch (protocol) {
        case PROTOCOL_MQTT: return "MQTT";
        case PROTOCOL_ZIGBEE: return "Zigbee";
        case PROTOCOL_MODBUS: return "Modbus";
        case PROTOCOL_HTTP: return "HTTP";
        case PROTOCOL_BLUETOOTH: return "Bluetooth";
        default: return "Unknown";
    }
}

const char* conversion_result_to_string(conversion_result_t result) {
    switch (result) {
        case CONVERT_SUCCESS: return "Success";
        case CONVERT_ERROR_PROTOCOL_NOT_SUPPORTED: return "Protocol not supported";
        case CONVERT_ERROR_DEVICE_NOT_FOUND: return "Device not found";
        case CONVERT_ERROR_DATA_FORMAT: return "Data format error";
        case CONVERT_ERROR_CONVERSION_FAILED: return "Conversion failed";
        case CONVERT_ERROR_BUFFER_OVERFLOW: return "Buffer overflow";
        case CONVERT_ERROR_PERMISSION_DENIED: return "Permission denied";
        case CONVERT_ERROR_TIMEOUT: return "Timeout";
        default: return "Unknown error";
    }
}

const char* data_quality_to_string(data_quality_t quality) {
    switch (quality) {
        case DATA_QUALITY_GOOD: return "Good";
        case DATA_QUALITY_UNCERTAIN: return "Uncertain";
        case DATA_QUALITY_BAD: return "Bad";
        default: return "Unknown";
    }
}

// 数据验证
bool converter_validate_unified_data(const unified_device_data_t* data) {
    if (!data) return false;

    // 基本字段验证
    if (data->device_id == 0 || data->device_type >= DEVICE_TYPE_MAX) {
        return false;
    }

    // 根据设备类型验证数据
    switch (data->device_type) {
        case DEVICE_TYPE_NUMBER:
            if (data->data.number_data.min_value > data->data.number_data.max_value) {
                return false;
            }
            break;

        case DEVICE_TYPE_MODE:
            if (data->data.mode_data.mode >= data->data.mode_data.mode_count) {
                return false;
            }
            break;

        case DEVICE_TYPE_SWITCH:
            if (data->data.switch_data.brightness > 100) {
                return false;
            }
            break;

        default:
            break;
    }

    return true;
}

bool converter_validate_address(const char* address, protocol_type_t protocol) {
    if (!address || strlen(address) == 0) return false;

    switch (protocol) {
        case PROTOCOL_MQTT:
            // MQTT主题验证
            return strlen(address) <= 63 && address[0] != '\0';

        case PROTOCOL_MODBUS:
            // Modbus地址验证（数字）
            for (const char* p = address; *p; p++) {
                if (*p < '0' || *p > '9') return false;
            }
            return true;

        case PROTOCOL_ZIGBEE:
            // Zigbee地址验证（十六进制）
            if (strlen(address) != 4) return false;
            for (const char* p = address; *p; p++) {
                if (!((*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'F') || (*p >= 'a' && *p <= 'f'))) {
                    return false;
                }
            }
            return true;

        default:
            return true; // 其他协议暂时不做验证
    }
}