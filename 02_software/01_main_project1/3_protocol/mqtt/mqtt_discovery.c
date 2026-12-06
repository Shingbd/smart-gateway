/**
 * @file mqtt_discovery.c
 * @brief Home Assistant MQTT Discovery 约定层设备自动发现实现
 *
 * 流程：MQTT 回调收到 <prefix>/<component>/<object_id>/config
 *   -> 轻量主题校验 + cJSON 解析
 *   -> 调用 device_manager_upsert_discovered() 幂等入表/去重更新
 * 回调路径全程在内存中完成，不做任何慢 I/O。
 */

#include "mqtt_discovery.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <cJSON.h>
#include "log.h"

typedef struct {
    char component[32];
    char node_id[64];
    char object_id[64];
} ha_discovery_topic_t;

static void copy_str_bounded(char *dst, size_t dst_size, const char *src, size_t src_len) {
    if (dst == NULL || dst_size == 0) return;
    if (src == NULL || src_len == 0) {
        dst[0] = '\0';
        return;
    }
    size_t n = (src_len < dst_size - 1) ? src_len : (dst_size - 1);
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void copy_cstr_safe(char *dst, size_t dst_size, const char *src) {
    if (dst == NULL || dst_size == 0) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    strncpy(dst, src, dst_size - 1);
    dst[dst_size - 1] = '\0';
}

static bool is_valid_prefix(const char *prefix) {
    if (prefix == NULL || prefix[0] == '\0') return false;
    for (const char *p = prefix; *p != '\0'; ++p) {
        if (*p == '/' || *p == '+' || *p == '#') {
            return false;
        }
    }
    return true;
}

/**
 * 解析 HA Discovery 主题：
 *   4 段：<prefix>/<component>/<object_id>/config
 *   5 段：<prefix>/<component>/<node_id>/<object_id>/config
 */
static bool parse_discovery_topic(const char *prefix, const char *topic, ha_discovery_topic_t *out) {
    if (!is_valid_prefix(prefix) || topic == NULL || topic[0] == '\0') {
        return false;
    }

    const char *seg_ptr[6] = {0};
    size_t seg_len[6] = {0};
    int seg_count = 0;

    const char *p = topic;
    while (*p != '\0') {
        if (seg_count >= 6) {
            return false;
        }
        const char *slash = strchr(p, '/');
        if (slash == NULL) {
            seg_ptr[seg_count] = p;
            seg_len[seg_count] = strlen(p);
            seg_count++;
            break;
        }
        seg_ptr[seg_count] = p;
        seg_len[seg_count] = (size_t)(slash - p);
        seg_count++;
        p = slash + 1;
        // 尾随 '/' 视为非法空段
        if (*p == '\0') {
            return false;
        }
    }

    if (seg_count != 4 && seg_count != 5) {
        return false;
    }

    for (int i = 0; i < seg_count; ++i) {
        if (seg_len[i] == 0) {
            return false;
        }
    }

    size_t prefix_len = strlen(prefix);
    if (seg_len[0] != prefix_len || memcmp(seg_ptr[0], prefix, prefix_len) != 0) {
        return false;
    }

    int last = seg_count - 1;
    if (seg_len[last] != 6 || memcmp(seg_ptr[last], "config", 6) != 0) {
        return false;
    }

    if (out != NULL) {
        memset(out, 0, sizeof(*out));
        copy_str_bounded(out->component, sizeof(out->component), seg_ptr[1], seg_len[1]);
        if (seg_count == 4) {
            copy_str_bounded(out->object_id, sizeof(out->object_id), seg_ptr[2], seg_len[2]);
        } else {
            copy_str_bounded(out->node_id, sizeof(out->node_id), seg_ptr[2], seg_len[2]);
            copy_str_bounded(out->object_id, sizeof(out->object_id), seg_ptr[3], seg_len[3]);
        }
    }

    return true;
}

static bool map_ha_component_to_device_type(const char *component, device_type_t *out_type) {
    if (component == NULL || out_type == NULL) return false;

    if (strcmp(component, "light") == 0 || strcmp(component, "switch") == 0) {
        *out_type = DEVICE_TYPE_SWITCH;
        return true;
    }
    if (strcmp(component, "sensor") == 0 || strcmp(component, "binary_sensor") == 0) {
        *out_type = DEVICE_TYPE_SENSOR;
        return true;
    }
    if (strcmp(component, "number") == 0) {
        *out_type = DEVICE_TYPE_NUMBER;
        return true;
    }
    if (strcmp(component, "select") == 0 || strcmp(component, "climate") == 0) {
        *out_type = DEVICE_TYPE_MODE;
        return true;
    }
    return false;
}

static const char *json_get_nonempty_string(const cJSON *obj, const char *key1, const char *key2) {
    if (obj == NULL) return NULL;
    const cJSON *item = (key1 != NULL) ? cJSON_GetObjectItemCaseSensitive(obj, key1) : NULL;
    if ((!item || !cJSON_IsString(item) || item->valuestring == NULL || item->valuestring[0] == '\0') &&
        key2 != NULL) {
        item = cJSON_GetObjectItemCaseSensitive(obj, key2);
    }
    if (item != NULL && cJSON_IsString(item) && item->valuestring != NULL && item->valuestring[0] != '\0') {
        return item->valuestring;
    }
    return NULL;
}

static bool is_blank_payload(const char *payload, size_t payload_len) {
    if (payload == NULL || payload_len == 0) return true;
    for (size_t i = 0; i < payload_len; ++i) {
        if (!isspace((unsigned char)payload[i])) {
            return false;
        }
    }
    return true;
}

mqtt_discovery_config_t mqtt_discovery_default_config(void) {
    mqtt_discovery_config_t cfg = {
        .discovery_prefix = MQTT_DISCOVERY_DEFAULT_PREFIX,
        .qos = MQTT_DISCOVERY_DEFAULT_QOS,
        .enabled = true
    };
    return cfg;
}

mqtt_discovery_result_t mqtt_discovery_init(mqtt_discovery_t *ctx,
                                            device_manager_t *device_manager,
                                            const mqtt_discovery_config_t *config) {
    if (ctx == NULL || device_manager == NULL) {
        return MQTT_DISCOVERY_ERR_NULL_PTR;
    }

    memset(ctx, 0, sizeof(*ctx));
    ctx->device_manager = device_manager;

    mqtt_discovery_config_t effective = (config != NULL) ? *config : mqtt_discovery_default_config();
    const char *prefix = (effective.discovery_prefix != NULL && effective.discovery_prefix[0] != '\0')
                             ? effective.discovery_prefix
                             : MQTT_DISCOVERY_DEFAULT_PREFIX;
    if (!is_valid_prefix(prefix)) {
        return MQTT_DISCOVERY_ERR_INVALID_TOPIC;
    }

    copy_cstr_safe(ctx->prefix_buf, sizeof(ctx->prefix_buf), prefix);
    ctx->config.discovery_prefix = ctx->prefix_buf;
    ctx->config.qos = (effective.qos >= 0 && effective.qos <= 2) ? effective.qos : MQTT_DISCOVERY_DEFAULT_QOS;
    ctx->config.enabled = effective.enabled;

    snprintf(ctx->subscribe_topic, sizeof(ctx->subscribe_topic), "%s/+/+/config", ctx->prefix_buf);

    LOG_INFO("MQTT discovery initialized (prefix=%s, topic=%s, enabled=%d)",
             ctx->prefix_buf, ctx->subscribe_topic, ctx->config.enabled ? 1 : 0);
    return MQTT_DISCOVERY_OK;
}

mqtt_discovery_result_t mqtt_discovery_subscribe(const mqtt_discovery_t *ctx,
                                                 mqtt_client_t *client) {
    if (ctx == NULL || client == NULL || client->interface == NULL || client->interface->subscribe == NULL) {
        return MQTT_DISCOVERY_ERR_NULL_PTR;
    }
    if (!ctx->config.enabled) {
        return MQTT_DISCOVERY_IGNORED;
    }

    if (client->interface->subscribe(client->instance, ctx->subscribe_topic, ctx->config.qos) != 0) {
        LOG_ERROR("Failed to subscribe discovery topic: %s", ctx->subscribe_topic);
        return MQTT_DISCOVERY_ERR_REGISTER_FAILED;
    }

    LOG_INFO("Subscribed to MQTT discovery topic: %s (qos=%d)",
             ctx->subscribe_topic, ctx->config.qos);
    return MQTT_DISCOVERY_OK;
}

bool mqtt_discovery_is_discovery_topic(const mqtt_discovery_t *ctx, const char *topic) {
    if (ctx == NULL || topic == NULL) {
        return false;
    }
    const char *prefix = (ctx->prefix_buf[0] != '\0') ? ctx->prefix_buf : MQTT_DISCOVERY_DEFAULT_PREFIX;
    return parse_discovery_topic(prefix, topic, NULL);
}

mqtt_discovery_result_t mqtt_discovery_parse_message(const char *prefix,
                                                     const char *topic,
                                                     const char *payload,
                                                     size_t payload_len,
                                                     device_info_t *out_device) {
    if (topic == NULL || out_device == NULL) {
        return MQTT_DISCOVERY_ERR_NULL_PTR;
    }

    const char *effective_prefix = (prefix != NULL && prefix[0] != '\0')
                                       ? prefix
                                       : MQTT_DISCOVERY_DEFAULT_PREFIX;

    ha_discovery_topic_t parsed_topic;
    if (!parse_discovery_topic(effective_prefix, topic, &parsed_topic)) {
        return MQTT_DISCOVERY_ERR_INVALID_TOPIC;
    }

    device_type_t dev_type = DEVICE_TYPE_MAX;
    if (!map_ha_component_to_device_type(parsed_topic.component, &dev_type)) {
        return MQTT_DISCOVERY_ERR_UNSUPPORTED_COMPONENT;
    }

    memset(out_device, 0, sizeof(*out_device));
    out_device->type = dev_type;

    // HA 约定：向 config 主题发布空 retained payload 表示注销/离线
    if (is_blank_payload(payload, payload_len)) {
        copy_cstr_safe(out_device->unique_id, sizeof(out_device->unique_id), parsed_topic.object_id);
        out_device->state = DEVICE_STATE_OFFLINE;
        return MQTT_DISCOVERY_REMOVED;
    }

    if (payload_len > MQTT_DISCOVERY_MAX_PAYLOAD) {
        return MQTT_DISCOVERY_ERR_PAYLOAD_TOO_LARGE;
    }

    char json_buf[MQTT_DISCOVERY_MAX_PAYLOAD + 1];
    memcpy(json_buf, payload, payload_len);
    json_buf[payload_len] = '\0';

    cJSON *root = cJSON_Parse(json_buf);
    if (root == NULL || !cJSON_IsObject(root)) {
        if (root != NULL) {
            cJSON_Delete(root);
        }
        return MQTT_DISCOVERY_ERR_INVALID_JSON;
    }

    // unique_id（支持 HA 缩写 uniq_id）为去重主键，必须存在且非空
    const char *unique_id = json_get_nonempty_string(root, "unique_id", "uniq_id");
    if (unique_id == NULL) {
        cJSON_Delete(root);
        return MQTT_DISCOVERY_ERR_MISSING_FIELD;
    }

    const cJSON *device_obj = cJSON_GetObjectItemCaseSensitive(root, "device");
    if (device_obj != NULL && !cJSON_IsObject(device_obj)) {
        device_obj = NULL;
    }

    // 名称优先取顶层 name，其次取 device.name，再回退到主题 object_id / unique_id
    const char *name = json_get_nonempty_string(root, "name", NULL);
    if (name == NULL && device_obj != NULL) {
        name = json_get_nonempty_string(device_obj, "name", NULL);
    }
    if (name == NULL) {
        name = (parsed_topic.object_id[0] != '\0') ? parsed_topic.object_id : unique_id;
    }

    // 标签优先取 device.model / manufacturer，回退为 HA component 名称
    const char *label = NULL;
    if (device_obj != NULL) {
        label = json_get_nonempty_string(device_obj, "model", "mdl");
        if (label == NULL) {
            label = json_get_nonempty_string(device_obj, "manufacturer", "mf");
        }
    }
    if (label == NULL) {
        label = parsed_topic.component;
    }

    const char *state_topic = json_get_nonempty_string(root, "state_topic", "stat_t");
    const char *command_topic = json_get_nonempty_string(root, "command_topic", "cmd_t");

    out_device->id = 0; // 由设备表按 unique_id 去重或分配内部 ID
    copy_cstr_safe(out_device->unique_id, sizeof(out_device->unique_id), unique_id);
    copy_cstr_safe(out_device->name, sizeof(out_device->name), name);
    copy_cstr_safe(out_device->label, sizeof(out_device->label), label);
    if (state_topic != NULL) {
        copy_cstr_safe(out_device->state_topic, sizeof(out_device->state_topic), state_topic);
    }
    if (command_topic != NULL) {
        copy_cstr_safe(out_device->command_topic, sizeof(out_device->command_topic), command_topic);
    }

    out_device->group = 0;
    out_device->state = DEVICE_STATE_ONLINE;

    // 映射少量类型相关元信息
    if (dev_type == DEVICE_TYPE_SWITCH) {
        out_device->params.switch_data.state = false;
        out_device->params.switch_data.brightness = (strcmp(parsed_topic.component, "light") == 0) ? 100 : 0;
    } else if (dev_type == DEVICE_TYPE_SENSOR || dev_type == DEVICE_TYPE_NUMBER) {
        const char *unit = json_get_nonempty_string(root, "unit_of_measurement", "unit_of_meas");
        if (unit != NULL) {
            copy_cstr_safe(out_device->params.number_data.unit,
                           sizeof(out_device->params.number_data.unit),
                           unit);
        }
        const cJSON *min_item = cJSON_GetObjectItemCaseSensitive(root, "min");
        const cJSON *max_item = cJSON_GetObjectItemCaseSensitive(root, "max");
        if (min_item != NULL && cJSON_IsNumber(min_item)) {
            out_device->params.number_data.min = (float)min_item->valuedouble;
        }
        if (max_item != NULL && cJSON_IsNumber(max_item)) {
            out_device->params.number_data.max = (float)max_item->valuedouble;
        }
    } else if (dev_type == DEVICE_TYPE_MODE) {
        out_device->params.mode_data.mode = 0;
        out_device->params.mode_data.max_modes = 4;
    }

    cJSON_Delete(root);
    return MQTT_DISCOVERY_OK;
}

mqtt_discovery_result_t mqtt_discovery_handle_message(mqtt_discovery_t *ctx,
                                                      const char *topic,
                                                      const char *payload,
                                                      size_t payload_len,
                                                      uint32_t *out_device_id,
                                                      bool *out_created) {
    if (ctx == NULL || ctx->device_manager == NULL || topic == NULL) {
        return MQTT_DISCOVERY_ERR_NULL_PTR;
    }
    if (!ctx->config.enabled) {
        return MQTT_DISCOVERY_IGNORED;
    }

    // 非发现主题快速返回，零堆分配
    if (!mqtt_discovery_is_discovery_topic(ctx, topic)) {
        return MQTT_DISCOVERY_IGNORED;
    }

    device_info_t discovered;
    mqtt_discovery_result_t parse_res = mqtt_discovery_parse_message(
        ctx->prefix_buf, topic, payload, payload_len, &discovered);

    if (parse_res == MQTT_DISCOVERY_REMOVED) {
        if (discovered.unique_id[0] != '\0') {
            (void)device_manager_set_state_by_unique_id(
                ctx->device_manager, discovered.unique_id, DEVICE_STATE_OFFLINE);
        }
        return MQTT_DISCOVERY_REMOVED;
    }

    if (parse_res != MQTT_DISCOVERY_OK) {
        __atomic_fetch_add(&ctx->parse_error_count, 1, __ATOMIC_RELAXED);
        LOG_WARN("MQTT discovery parse failed: topic=%s, reason=%s",
                 topic, mqtt_discovery_result_to_string(parse_res));
        return parse_res;
    }

    uint32_t dev_id = 0;
    bool created = false;
    device_error_t reg_res = device_manager_upsert_discovered(
        ctx->device_manager, &discovered, &dev_id, &created);
    if (reg_res != DEVICE_OK) {
        LOG_ERROR("MQTT discovery register failed: unique_id=%s, err=%d",
                  discovered.unique_id, reg_res);
        return MQTT_DISCOVERY_ERR_REGISTER_FAILED;
    }

    if (created) {
        __atomic_fetch_add(&ctx->discovered_new_count, 1, __ATOMIC_RELAXED);
    } else {
        __atomic_fetch_add(&ctx->discovered_upd_count, 1, __ATOMIC_RELAXED);
    }

    if (out_device_id != NULL) {
        *out_device_id = dev_id;
    }
    if (out_created != NULL) {
        *out_created = created;
    }

    return MQTT_DISCOVERY_OK;
}

const char *mqtt_discovery_result_to_string(mqtt_discovery_result_t result) {
    switch (result) {
        case MQTT_DISCOVERY_OK: return "OK";
        case MQTT_DISCOVERY_IGNORED: return "IGNORED";
        case MQTT_DISCOVERY_REMOVED: return "REMOVED";
        case MQTT_DISCOVERY_ERR_NULL_PTR: return "NULL_PTR";
        case MQTT_DISCOVERY_ERR_INVALID_TOPIC: return "INVALID_TOPIC";
        case MQTT_DISCOVERY_ERR_INVALID_JSON: return "INVALID_JSON";
        case MQTT_DISCOVERY_ERR_MISSING_FIELD: return "MISSING_FIELD";
        case MQTT_DISCOVERY_ERR_UNSUPPORTED_COMPONENT: return "UNSUPPORTED_COMPONENT";
        case MQTT_DISCOVERY_ERR_PAYLOAD_TOO_LARGE: return "PAYLOAD_TOO_LARGE";
        case MQTT_DISCOVERY_ERR_REGISTER_FAILED: return "REGISTER_FAILED";
        default: return "UNKNOWN";
    }
}
