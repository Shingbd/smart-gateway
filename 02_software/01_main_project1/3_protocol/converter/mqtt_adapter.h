#ifndef MQTT_ADAPTER_H
#define MQTT_ADAPTER_H

#include "unified_converter.h"
#include "../mqtt/mqtt_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

// 使用MQTT平台中已定义的mqtt_message_t
typedef mqtt_message_t mqtt_adapter_message_t;

// MQTT设备配置
typedef struct {
    uint32_t device_id;          // 统一设备ID
    char topic_prefix[32];       // 主题前缀
    device_type_t device_type;   // 设备类型
    bool subscribe;              // 是否订阅
    bool publish;                // 是否发布
    int publish_interval;        // 发布间隔（秒）
} mqtt_device_config_t;

// MQTT适配器上下文
typedef struct {
    mqtt_client_t* mqtt_client;  // MQTT客户端
    protocol_converter_t* converter; // 协议转换器
    mqtt_device_config_t* device_configs; // 设备配置
    size_t config_count;         // 配置数量
    pthread_mutex_t mutex;       // 互斥锁
    bool initialized;            // 初始化标志
} mqtt_adapter_context_t;

// MQTT适配器生命周期
conversion_result_t mqtt_adapter_init(mqtt_adapter_context_t* ctx,
                                    protocol_converter_t* converter,
                                    mqtt_client_t* mqtt_client);

void mqtt_adapter_cleanup(mqtt_adapter_context_t* ctx);

// 设备配置管理
conversion_result_t mqtt_adapter_add_device(mqtt_adapter_context_t* ctx,
                                          uint32_t device_id,
                                          const char* topic_prefix,
                                          device_type_t device_type,
                                          bool subscribe,
                                          bool publish,
                                          int publish_interval);

conversion_result_t mqtt_adapter_remove_device(mqtt_adapter_context_t* ctx,
                                             uint32_t device_id);

// 协议转换函数
conversion_result_t mqtt_to_unified(const protocol_raw_data_t* raw_data,
                                  unified_device_data_t* unified_data);

conversion_result_t unified_to_mqtt(const unified_device_data_t* unified_data,
                                  protocol_raw_data_t* raw_data);

// 消息处理回调函数
void mqtt_adapter_message_handler(const char* topic, const char* payload,
                                int qos, void* user_data);

// 主动发布设备状态
conversion_result_t mqtt_adapter_publish_device_status(mqtt_adapter_context_t* ctx,
                                                      uint32_t device_id);

// 定时发布所有设备状态
void mqtt_adapter_publish_all_devices(mqtt_adapter_context_t* ctx);

// 工具函数
const char* mqtt_device_type_to_topic(device_type_t device_type);
conversion_result_t mqtt_parse_json_payload(const char* payload,
                                          device_type_t device_type,
                                          unified_device_data_t* data);
conversion_result_t mqtt_build_json_payload(const unified_device_data_t* data,
                                          char* payload, size_t payload_size);

// 主题生成函数
void mqtt_generate_topic(char* topic, size_t topic_size,
                        const char* prefix, const char* suffix,
                        const char* action);

#ifdef __cplusplus
}
#endif

#endif // MQTT_ADAPTER_H