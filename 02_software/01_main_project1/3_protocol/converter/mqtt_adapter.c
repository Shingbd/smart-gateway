#include "mqtt_adapter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <cJSON.h>
#include "log.h"
#include "mqtt_platform.h"

// 内部函数声明
static conversion_result_t parse_switch_json(const char* payload, unified_device_data_t* data);
static conversion_result_t parse_number_json(const char* payload, unified_device_data_t* data);
static conversion_result_t parse_mode_json(const char* payload, unified_device_data_t* data);
static conversion_result_t parse_sensor_json(const char* payload, unified_device_data_t* data);

static conversion_result_t build_switch_json(const unified_device_data_t* data, char* payload, size_t size);
static conversion_result_t build_number_json(const unified_device_data_t* data, char* payload, size_t size);
static conversion_result_t build_mode_json(const unified_device_data_t* data, char* payload, size_t size);
static conversion_result_t build_sensor_json(const unified_device_data_t* data, char* payload, size_t size);

static mqtt_device_config_t* find_device_config(mqtt_adapter_context_t* ctx, uint32_t device_id);

// MQTT适配器初始化
conversion_result_t mqtt_adapter_init(mqtt_adapter_context_t* ctx,
                                    protocol_converter_t* converter,
                                    mqtt_client_t* mqtt_client) {
    if (!ctx || !converter || !mqtt_client) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    memset(ctx, 0, sizeof(mqtt_adapter_context_t));
    mqtt_client->interface->set_message_callback(mqtt_client->instance, mqtt_adapter_message_handler, NULL);
    // mqtt_client->interface->set_state_callback(mqtt_client->instance, mqtt_state_change_handler, NULL);

    ctx->mqtt_client = mqtt_client;
    ctx->converter = converter;
    ctx->initialized = false;


    // 初始化互斥锁
    if (pthread_mutex_init(&ctx->mutex, NULL) != 0) {
        LOG_ERROR("[MQTT_ADAPTER] 互斥锁初始化失败\n");
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    // 注册转换函数到转换器
    converter->to_unified[PROTOCOL_MQTT] = mqtt_to_unified;
    converter->from_unified[PROTOCOL_MQTT] = unified_to_mqtt;

    ctx->initialized = true;
    LOG_INFO("[MQTT_ADAPTER] MQTT适配器初始化成功\n");
    return CONVERT_SUCCESS;
}

// 清理MQTT适配器
void mqtt_adapter_cleanup(mqtt_adapter_context_t* ctx) {
    if (!ctx) return;

    pthread_mutex_lock(&ctx->mutex);

    if (ctx->device_configs) {
        free(ctx->device_configs);
        ctx->device_configs = NULL;
    }
    ctx->config_count = 0;

    pthread_mutex_unlock(&ctx->mutex);
    pthread_mutex_destroy(&ctx->mutex);

    ctx->initialized = false;
    LOG_INFO("[MQTT_ADAPTER] MQTT适配器已清理\n");
}

// 添加MQTT设备
conversion_result_t mqtt_adapter_add_device(mqtt_adapter_context_t* ctx,
                                          uint32_t device_id,
                                          const char* topic_prefix,
                                          device_type_t device_type,
                                          bool subscribe,
                                          bool publish,
                                          int publish_interval) {
    if (!ctx || !ctx->initialized || !topic_prefix) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&ctx->mutex);

    // 检查设备是否已存在
    if (find_device_config(ctx, device_id) != NULL) {
        pthread_mutex_unlock(&ctx->mutex);
        return CONVERT_ERROR_DATA_FORMAT; // 设备已存在
    }

    // 扩展设备配置数组
    mqtt_device_config_t* new_configs = realloc(ctx->device_configs,
                                               (ctx->config_count + 1) * sizeof(mqtt_device_config_t));
    if (!new_configs) {
        pthread_mutex_unlock(&ctx->mutex);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    ctx->device_configs = new_configs;

    // 添加新设备配置
    mqtt_device_config_t* config = &ctx->device_configs[ctx->config_count];
    config->device_id = device_id;
    strncpy(config->topic_prefix, topic_prefix, sizeof(config->topic_prefix) - 1);
    config->topic_prefix[sizeof(config->topic_prefix) - 1] = '\0';
    config->device_type = device_type;
    config->subscribe = subscribe;
    config->publish = publish;
    config->publish_interval = publish_interval;

    ctx->config_count++;

    // 如果需要订阅，订阅相关主题
    if (subscribe && ctx->mqtt_client) {
        char subscribe_topic[128];
        mqtt_generate_topic(subscribe_topic, sizeof(subscribe_topic),
                           topic_prefix, "set", NULL);

        // 调用MQTT订阅函数
        if (ctx->mqtt_client->interface->subscribe(ctx->mqtt_client->instance, topic_prefix, 1) != 0)
        {
            LOG_ERROR("[MQTT_ADAPTER] subscribe failed");
        }

    }

    pthread_mutex_unlock(&ctx->mutex);

    LOG_INFO("[MQTT_ADAPTER] 添加MQTT设备: ID=%u, 主题=%s, 类型=%s\n",
           device_id, topic_prefix, mqtt_device_type_to_topic(device_type));
    return CONVERT_SUCCESS;
}

// 查找设备配置
static mqtt_device_config_t* find_device_config(mqtt_adapter_context_t* ctx, uint32_t device_id) {
    for (size_t i = 0; i < ctx->config_count; i++) {
        if (ctx->device_configs[i].device_id == device_id) {
            return &ctx->device_configs[i];
        }
    }
    return NULL;
}

// MQTT协议转统一格式
conversion_result_t mqtt_to_unified(const protocol_raw_data_t* raw_data,
                                  unified_device_data_t* unified_data) {
    if (!raw_data || !unified_data || raw_data->protocol != PROTOCOL_MQTT) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    // 从原始数据中提取MQTT消息
    mqtt_message_t* mqtt_msg = (mqtt_message_t*)raw_data->raw_data;
    if (!mqtt_msg) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    // 初始化统一数据结构
    memset(unified_data, 0, sizeof(unified_device_data_t));
    unified_data->src_protocol = PROTOCOL_MQTT;
    unified_data->timestamp = mqtt_msg->timestamp;
    unified_data->direction = DATA_DIR_INGRESS;

    // 解析MQTT主题获取设备信息
    // 主题格式: home/device/{device_id}/{action}
    char topic_copy[64];
    strncpy(topic_copy, mqtt_msg->topic, sizeof(topic_copy) - 1);
    topic_copy[sizeof(topic_copy) - 1] = '\0';

    char* token = strtok(topic_copy, "/");
    int segment = 0;
    uint32_t device_id = 0;
    char action[16] = {0};

    while (token != NULL && segment < 4) {
        switch (segment) {
            case 0: // "home"
                break;
            case 1: // "device"
                break;
            case 2: // device_id
                device_id = (uint32_t)strtoul(token, NULL, 10);
                break;
            case 3: // action
                strncpy(action, token, sizeof(action) - 1);
                break;
        }
        token = strtok(NULL, "/");
        segment++;
    }

    if (device_id == 0) {
        LOG_ERROR("[MQTT_ADAPTER] 无法从主题解析设备ID: %s\n", mqtt_msg->topic);
        return CONVERT_ERROR_DEVICE_NOT_FOUND;
    }

    unified_data->device_id = device_id;

    // 根据action确定数据方向
    if (strcmp(action, "set") == 0) {
        unified_data->direction = DATA_DIR_EGRESS;
        unified_data->writable = true;
    } else {
        unified_data->direction = DATA_DIR_INGRESS;
        unified_data->writable = false;
    }

    // 解析JSON载荷
    conversion_result_t result = mqtt_parse_json_payload(mqtt_msg->payload,
                                                       unified_data->device_type,
                                                       unified_data);

    if (result == CONVERT_SUCCESS) {
        LOG_INFO("MQTT->统一: 设备=%u, 值=%s\n",
               device_id, mqtt_msg->payload);
    }

    return result;
}

// 统一格式转MQTT协议
conversion_result_t unified_to_mqtt(const unified_device_data_t* unified_data,
                                  protocol_raw_data_t* raw_data) {
    if (!unified_data || !raw_data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    // 创建MQTT消息结构
    mqtt_message_t mqtt_msg;
    memset(&mqtt_msg, 0, sizeof(mqtt_msg));
    mqtt_msg.timestamp = unified_data->timestamp;
    mqtt_msg.qos = 1; // 默认QoS为1
    mqtt_msg.retained = false;

    // 生成MQTT主题
    if (unified_data->direction == DATA_DIR_EGRESS) {
        // 发送命令到设备
        mqtt_generate_topic(mqtt_msg.topic, sizeof(mqtt_msg.topic),
                           "home/device", "set", NULL);
    } else {
        // 发布设备状态
        mqtt_generate_topic(mqtt_msg.topic, sizeof(mqtt_msg.topic),
                           "home/device", "status", NULL);
    }

    // 替换设备ID占位符
    char topic_with_id[64];
    snprintf(topic_with_id, sizeof(topic_with_id), mqtt_msg.topic, unified_data->device_id);
    strncpy(mqtt_msg.topic, topic_with_id, sizeof(mqtt_msg.topic) - 1);

    // 构建JSON载荷
    conversion_result_t result = mqtt_build_json_payload(unified_data,
                                                       mqtt_msg.payload,
                                                       sizeof(mqtt_msg.payload));

    if (result == CONVERT_SUCCESS) {
        LOG_INFO("统一->MQTT: 设备=%u, 主题=%s, 载荷=%s\n",
               unified_data->device_id, mqtt_msg.topic, mqtt_msg.payload);

        // 设置原始数据
        raw_data->protocol = PROTOCOL_MQTT;
        raw_data->raw_data = malloc(sizeof(mqtt_message_t));
        if (raw_data->raw_data) {
            memcpy(raw_data->raw_data, &mqtt_msg, sizeof(mqtt_message_t));
            raw_data->data_size = sizeof(mqtt_message_t);
            strncpy(raw_data->device_address, mqtt_msg.topic, sizeof(raw_data->device_address) - 1);
            raw_data->timestamp = unified_data->timestamp;
        } else {
            result = CONVERT_ERROR_CONVERSION_FAILED;
        }
    }

    return result;
}

// MQTT消息处理回调
void mqtt_adapter_message_handler(const char* topic, const char* payload,
                                int qos, void* user_data) {
    if (!topic || !payload || !user_data) {
        return;
    }

    mqtt_adapter_context_t* ctx = (mqtt_adapter_context_t*)user_data;

    LOG_INFO("收到MQTT消息: %s = %s\n", topic, payload);

    // 创建原始数据结构
    protocol_raw_data_t raw_data;
    memset(&raw_data, 0, sizeof(raw_data));
    raw_data.protocol = PROTOCOL_MQTT;
    strncpy(raw_data.device_address, topic, sizeof(raw_data.device_address) - 1);
    raw_data.timestamp = time(NULL);

    // 创建MQTT消息
    mqtt_message_t mqtt_msg;
    strncpy(mqtt_msg.topic, topic, sizeof(mqtt_msg.topic) - 1);
    mqtt_msg.topic[sizeof(mqtt_msg.topic) - 1] = '\0';
    strncpy(mqtt_msg.payload, payload, sizeof(mqtt_msg.payload) - 1);
    mqtt_msg.payload[sizeof(mqtt_msg.payload) - 1] = '\0';
    mqtt_msg.qos = qos;
    mqtt_msg.retained = false;
    mqtt_msg.timestamp = raw_data.timestamp;

    raw_data.raw_data = &mqtt_msg;
    raw_data.data_size = sizeof(mqtt_msg);

    // 转换为统一格式
    unified_device_data_t unified_data;
    conversion_result_t result = mqtt_to_unified(&raw_data, &unified_data);

    if (result == CONVERT_SUCCESS) {
        // 发送到协议转换器进行自动路由
        converter_auto_route(ctx->converter, &unified_data);
    } else {
        LOG_INFO("消息转换失败: %s\n",
               conversion_result_to_string(result));
    }
}

// 发布设备状态
conversion_result_t mqtt_adapter_publish_device_status(mqtt_adapter_context_t* ctx,
                                                      uint32_t device_id) {
    if (!ctx || !ctx->initialized || !ctx->converter) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    // TODO: 从设备管理器获取设备状态
    // 这里暂时创建一个示例数据
    unified_device_data_t device_data;
    memset(&device_data, 0, sizeof(device_data));
    device_data.device_id = device_id;
    device_data.device_type = DEVICE_TYPE_SENSOR;
    device_data.src_protocol = PROTOCOL_MQTT;
    device_data.direction = DATA_DIR_INGRESS;
    device_data.timestamp = time(NULL);
    device_data.data.sensor_data.temperature = 25.5f;
    device_data.data.sensor_data.humidity = 60.0f;
    device_data.quality = DATA_QUALITY_GOOD;

    // 转换为MQTT格式
    protocol_raw_data_t raw_data;
    conversion_result_t result = unified_to_mqtt(&device_data, &raw_data);

    if (result == CONVERT_SUCCESS) {
        // TODO: 调用MQTT发布函数
        mqtt_message_t* mqtt_msg = (mqtt_message_t*)raw_data.raw_data;
        printf("[MQTT_ADAPTER] 发布设备状态: %s = %s\n",
               mqtt_msg->topic, mqtt_msg->payload);

        // 清理内存
        if (raw_data.raw_data) {
            free(raw_data.raw_data);
        }
    }

    return result;
}

// 解析JSON载荷
conversion_result_t mqtt_parse_json_payload(const char* payload,
                                          device_type_t device_type,
                                          unified_device_data_t* data) {
    cJSON* json = cJSON_Parse(payload);
    if (!json) {
        LOG_ERROR("JSON解析失败: %s\n", payload);
        return CONVERT_ERROR_DATA_FORMAT;
    }

    conversion_result_t result = CONVERT_SUCCESS;

    switch (device_type) {
        case DEVICE_TYPE_SWITCH:
            data->device_type = DEVICE_TYPE_SWITCH;
            result = parse_switch_json(payload, data);
            break;

        case DEVICE_TYPE_NUMBER:
            data->device_type = DEVICE_TYPE_NUMBER;
            result = parse_number_json(payload, data);
            break;

        case DEVICE_TYPE_MODE:
            data->device_type = DEVICE_TYPE_MODE;
            result = parse_mode_json(payload, data);
            break;

        case DEVICE_TYPE_SENSOR:
            data->device_type = DEVICE_TYPE_SENSOR;
            result = parse_sensor_json(payload, data);
            break;

        default:
            // 尝试自动检测类型
            cJSON* state = cJSON_GetObjectItem(json, "state");
            cJSON* value = cJSON_GetObjectItem(json, "value");
            cJSON* temperature = cJSON_GetObjectItem(json, "temperature");

            if (state) {
                data->device_type = DEVICE_TYPE_SWITCH;
                result = parse_switch_json(payload, data);
            } else if (value) {
                data->device_type = DEVICE_TYPE_NUMBER;
                result = parse_number_json(payload, data);
            } else if (temperature) {
                data->device_type = DEVICE_TYPE_SENSOR;
                result = parse_sensor_json(payload, data);
            } else {
                result = CONVERT_ERROR_DATA_FORMAT;
            }
            break;
    }

    cJSON_Delete(json);
    return result;
}

// 构建JSON载荷
conversion_result_t mqtt_build_json_payload(const unified_device_data_t* data,
                                          char* payload, size_t payload_size) {
    if (!data || !payload || payload_size == 0) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    conversion_result_t result = CONVERT_SUCCESS;

    switch (data->device_type) {
        case DEVICE_TYPE_SWITCH:
            result = build_switch_json(data, payload, payload_size);
            break;

        case DEVICE_TYPE_NUMBER:
            result = build_number_json(data, payload, payload_size);
            break;

        case DEVICE_TYPE_MODE:
            result = build_mode_json(data, payload, payload_size);
            break;

        case DEVICE_TYPE_SENSOR:
            result = build_sensor_json(data, payload, payload_size);
            break;

        default:
            result = CONVERT_ERROR_DATA_FORMAT;
            break;
    }

    return result;
}

// 解析开关设备JSON
static conversion_result_t parse_switch_json(const char* payload, unified_device_data_t* data) {
    cJSON* json = cJSON_Parse(payload);
    if (!json) return CONVERT_ERROR_DATA_FORMAT;

    cJSON* state = cJSON_GetObjectItem(json, "state");
    if (state && cJSON_IsBool(state)) {
        data->data.switch_data.state = cJSON_IsTrue(state);
    } else if (state && cJSON_IsNumber(state)) {
        data->data.switch_data.state = (state->valuedouble != 0);
    }

    cJSON* brightness = cJSON_GetObjectItem(json, "brightness");
    if (brightness && cJSON_IsNumber(brightness)) {
        data->data.switch_data.brightness = (uint8_t)brightness->valuedouble;
        data->data.switch_data.dimmable = true;
    }

    cJSON_Delete(json);
    return CONVERT_SUCCESS;
}

// 解析数值设备JSON
static conversion_result_t parse_number_json(const char* payload, unified_device_data_t* data) {
    cJSON* json = cJSON_Parse(payload);
    if (!json) return CONVERT_ERROR_DATA_FORMAT;

    cJSON* value = cJSON_GetObjectItem(json, "value");
    if (value && cJSON_IsNumber(value)) {
        data->data.number_data.value = (float)value->valuedouble;
    }

    cJSON* unit = cJSON_GetObjectItem(json, "unit");
    if (unit && cJSON_IsString(unit)) {
        strncpy(data->data.number_data.unit, value->valuestring,
               sizeof(data->data.number_data.unit) - 1);
    }

    cJSON* min = cJSON_GetObjectItem(json, "min");
    if (min && cJSON_IsNumber(min)) {
        data->data.number_data.min_value = (float)min->valuedouble;
    }

    cJSON* max = cJSON_GetObjectItem(json, "max");
    if (max && cJSON_IsNumber(max)) {
        data->data.number_data.max_value = (float)max->valuedouble;
    }

    cJSON_Delete(json);
    return CONVERT_SUCCESS;
}

// 解析模式设备JSON
static conversion_result_t parse_mode_json(const char* payload, unified_device_data_t* data) {
    cJSON* json = cJSON_Parse(payload);
    if (!json) return CONVERT_ERROR_DATA_FORMAT;

    cJSON* mode = cJSON_GetObjectItem(json, "mode");
    if (mode && cJSON_IsNumber(mode)) {
        data->data.mode_data.mode = (uint8_t)mode->valuedouble;
    }

    cJSON_Delete(json);
    return CONVERT_SUCCESS;
}

// 解析传感器设备JSON
static conversion_result_t parse_sensor_json(const char* payload, unified_device_data_t* data) {
    cJSON* json = cJSON_Parse(payload);
    if (!json) return CONVERT_ERROR_DATA_FORMAT;

    cJSON* temperature = cJSON_GetObjectItem(json, "temperature");
    if (temperature && cJSON_IsNumber(temperature)) {
        data->data.sensor_data.temperature = (float)temperature->valuedouble;
    }

    cJSON* humidity = cJSON_GetObjectItem(json, "humidity");
    if (humidity && cJSON_IsNumber(humidity)) {
        data->data.sensor_data.humidity = (float)humidity->valuedouble;
    }

    cJSON* pressure = cJSON_GetObjectItem(json, "pressure");
    if (pressure && cJSON_IsNumber(pressure)) {
        data->data.sensor_data.pressure = (float)pressure->valuedouble;
    }

    cJSON* luminosity = cJSON_GetObjectItem(json, "luminosity");
    if (luminosity && cJSON_IsNumber(luminosity)) {
        data->data.sensor_data.luminosity = (uint32_t)luminosity->valuedouble;
    }

    cJSON* motion = cJSON_GetObjectItem(json, "motion");
    if (motion && cJSON_IsBool(motion)) {
        data->data.sensor_data.motion = cJSON_IsTrue(motion);
    }

    cJSON_Delete(json);
    return CONVERT_SUCCESS;
}

// 构建开关设备JSON
static conversion_result_t build_switch_json(const unified_device_data_t* data, char* payload, size_t size) {
    cJSON* json = cJSON_CreateObject();
    if (!json) return CONVERT_ERROR_CONVERSION_FAILED;

    cJSON_AddBoolToObject(json, "state", data->data.switch_data.state);

    if (data->data.switch_data.dimmable) {
        cJSON_AddNumberToObject(json, "brightness", data->data.switch_data.brightness);
    }

    char* json_str = cJSON_PrintUnformatted(json);
    if (json_str) {
        strncpy(payload, json_str, size - 1);
        payload[size - 1] = '\0';
        free(json_str);
    }

    cJSON_Delete(json);
    return CONVERT_SUCCESS;
}

// 构建数值设备JSON
static conversion_result_t build_number_json(const unified_device_data_t* data, char* payload, size_t size) {
    cJSON* json = cJSON_CreateObject();
    if (!json) return CONVERT_ERROR_CONVERSION_FAILED;

    cJSON_AddNumberToObject(json, "value", data->data.number_data.value);

    if (data->data.number_data.unit[0] != '\0') {
        cJSON_AddStringToObject(json, "unit", data->data.number_data.unit);
    }

    char* json_str = cJSON_PrintUnformatted(json);
    if (json_str) {
        strncpy(payload, json_str, size - 1);
        payload[size - 1] = '\0';
        free(json_str);
    }

    cJSON_Delete(json);
    return CONVERT_SUCCESS;
}

// 构建模式设备JSON
static conversion_result_t build_mode_json(const unified_device_data_t* data, char* payload, size_t size) {
    cJSON* json = cJSON_CreateObject();
    if (!json) return CONVERT_ERROR_CONVERSION_FAILED;

    cJSON_AddNumberToObject(json, "mode", data->data.mode_data.mode);

    char* json_str = cJSON_PrintUnformatted(json);
    if (json_str) {
        strncpy(payload, json_str, size - 1);
        payload[size - 1] = '\0';
        free(json_str);
    }

    cJSON_Delete(json);
    return CONVERT_SUCCESS;
}

// 构建传感器设备JSON
static conversion_result_t build_sensor_json(const unified_device_data_t* data, char* payload, size_t size) {
    cJSON* json = cJSON_CreateObject();
    if (!json) return CONVERT_ERROR_CONVERSION_FAILED;

    cJSON_AddNumberToObject(json, "temperature", data->data.sensor_data.temperature);
    cJSON_AddNumberToObject(json, "humidity", data->data.sensor_data.humidity);
    cJSON_AddNumberToObject(json, "pressure", data->data.sensor_data.pressure);
    cJSON_AddNumberToObject(json, "luminosity", data->data.sensor_data.luminosity);
    cJSON_AddBoolToObject(json, "motion", data->data.sensor_data.motion);

    char* json_str = cJSON_PrintUnformatted(json);
    if (json_str) {
        strncpy(payload, json_str, size - 1);
        payload[size - 1] = '\0';
        free(json_str);
    }

    cJSON_Delete(json);
    return CONVERT_SUCCESS;
}

// 工具函数
const char* mqtt_device_type_to_topic(device_type_t device_type) {
    switch (device_type) {
        case DEVICE_TYPE_SWITCH: return "switch";
        case DEVICE_TYPE_NUMBER: return "sensor";
        case DEVICE_TYPE_MODE: return "mode";
        case DEVICE_TYPE_SENSOR: return "multisensor";
        default: return "unknown";
    }
}

// 生成MQTT主题
void mqtt_generate_topic(char* topic, size_t topic_size,
                        const char* prefix, const char* suffix,
                        const char* action) {
    if (!topic || topic_size == 0) return;

    if (suffix && action) {
        snprintf(topic, topic_size, "%s/%%u/%s/%s", prefix, suffix, action);
    } else if (suffix) {
        snprintf(topic, topic_size, "%s/%%u/%s", prefix, suffix);
    } else {
        snprintf(topic, topic_size, "%s/%%u", prefix);
    }
}