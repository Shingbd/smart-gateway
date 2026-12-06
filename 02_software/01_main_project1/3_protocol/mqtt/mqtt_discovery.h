/**
 * @file mqtt_discovery.h
 * @brief 基于 Home Assistant MQTT Discovery 约定的设备自动发现模块
 *
 * 说明：当前自动发现仅实现 MQTT 约定层（Home Assistant MQTT Discovery）；
 * Modbus / Zigbee 保持原有显式注册路径，零改动。
 *
 * 主题约定：
 *   默认订阅：homeassistant/+/+/config
 *   解析兼容：
 *     - <prefix>/<component>/<object_id>/config
 *     - <prefix>/<component>/<node_id>/<object_id>/config
 */

#ifndef HOME_GATWAY_MQTT_DISCOVERY_H
#define HOME_GATWAY_MQTT_DISCOVERY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "device_manage.h"
#include "mqtt_client.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MQTT_DISCOVERY_DEFAULT_PREFIX   "homeassistant"
#define MQTT_DISCOVERY_DEFAULT_TOPIC    "homeassistant/+/+/config"
#define MQTT_DISCOVERY_DEFAULT_QOS      1
#define MQTT_DISCOVERY_MAX_PAYLOAD      2048

typedef enum {
    MQTT_DISCOVERY_OK = 0,                    // 发现成功并已入表/去重更新
    MQTT_DISCOVERY_IGNORED,                   // 非发现主题（交由其他业务回调处理）
    MQTT_DISCOVERY_REMOVED,                   // 空 payload 清除消息（设备标记离线）
    MQTT_DISCOVERY_ERR_NULL_PTR,              // 空指针参数
    MQTT_DISCOVERY_ERR_INVALID_TOPIC,         // 发现主题格式非法
    MQTT_DISCOVERY_ERR_INVALID_JSON,          // JSON 格式非法
    MQTT_DISCOVERY_ERR_MISSING_FIELD,         // 缺少必要字段（如 unique_id）
    MQTT_DISCOVERY_ERR_UNSUPPORTED_COMPONENT, // 不支持的 HA component 类型
    MQTT_DISCOVERY_ERR_PAYLOAD_TOO_LARGE,     // payload 超过安全上限
    MQTT_DISCOVERY_ERR_REGISTER_FAILED        // 写入设备表失败
} mqtt_discovery_result_t;

typedef struct {
    const char *discovery_prefix;   // 发现主题前缀，默认 "homeassistant"
    int qos;                        // 订阅 QoS，默认 1
    bool enabled;                   // 是否开启自动发现，默认 true
} mqtt_discovery_config_t;

typedef struct {
    mqtt_discovery_config_t config;
    char prefix_buf[64];            // 前缀拷贝，避免悬垂指针
    char subscribe_topic[128];      // 实际订阅主题 "<prefix>/+/+/config"
    device_manager_t *device_manager;
    uint32_t discovered_new_count;  // 统计：新发现入表次数
    uint32_t discovered_upd_count;  // 统计：重复发现去重更新次数
    uint32_t parse_error_count;     // 统计：解析失败次数
} mqtt_discovery_t;

// 获取默认发现配置（prefix="homeassistant", qos=1, enabled=true）
mqtt_discovery_config_t mqtt_discovery_default_config(void);

// 初始化 MQTT 发现上下文并绑定设备管理器
mqtt_discovery_result_t mqtt_discovery_init(mqtt_discovery_t *ctx,
                                            device_manager_t *device_manager,
                                            const mqtt_discovery_config_t *config);

// 向 MQTT 客户端订阅发现主题（homeassistant/+/+/config）
mqtt_discovery_result_t mqtt_discovery_subscribe(const mqtt_discovery_t *ctx,
                                                 mqtt_client_t *client);

// 快速判断主题是否属于 HA MQTT Discovery 主题（无动态内存分配）
bool mqtt_discovery_is_discovery_topic(const mqtt_discovery_t *ctx, const char *topic);

// 纯解析函数：将 HA Discovery 主题与 JSON payload 映射为 device_info_t（不依赖 broker）
mqtt_discovery_result_t mqtt_discovery_parse_message(const char *prefix,
                                                     const char *topic,
                                                     const char *payload,
                                                     size_t payload_len,
                                                     device_info_t *out_device);

// MQTT 回调入口：轻量解析 -> 幂等写入设备表（回调内无慢 I/O）
mqtt_discovery_result_t mqtt_discovery_handle_message(mqtt_discovery_t *ctx,
                                                      const char *topic,
                                                      const char *payload,
                                                      size_t payload_len,
                                                      uint32_t *out_device_id,
                                                      bool *out_created);

// 结果码转可读字符串
const char *mqtt_discovery_result_to_string(mqtt_discovery_result_t result);

#ifdef __cplusplus
}
#endif

#endif // HOME_GATWAY_MQTT_DISCOVERY_H
