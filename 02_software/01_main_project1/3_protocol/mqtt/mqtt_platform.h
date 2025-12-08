#ifndef MQTT_PLATFORM_H
#define MQTT_PLATFORM_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// MQTT状态枚举
typedef enum {
    MQTT_STATE_DISCONNECTED,  // 未连接
    MQTT_STATE_CONNECTING,    // 连接中
    MQTT_STATE_CONNECTED,     // 已连接
    MQTT_STATE_DISCONNECTING, // 断开连接中
    MQTT_STATE_ERROR          // 错误状态
} mqtt_state_t;

// 消息接收回调函数类型
typedef void (*mqtt_message_callback_t)(const char* topic, const void* payload, size_t payload_len, void* context);

// 状态变化回调函数类型
typedef void (*mqtt_state_callback_t)(mqtt_state_t state, void* context);

// MQTT配置结构体
typedef struct mqtt_config_t {
    const char* broker_address;  // MQTT代理地址
    const char* client_id;       // 客户端ID
    const char* username;        // 用户名（可选）
    const char* password;        // 密码（可选）
    int keepalive_interval;      // 保活时间（秒）
    int clean_session;           // 清除会话标志
    int port;                    // 端口号，默认1883
    int qos_level;               // QoS等级
} mqtt_config_t;

// MQTT消息结构体
typedef struct mqtt_message_t {
    const char* topic;           // 消息主题
    const void* payload;         // 消息负载
    size_t payload_len;          // 负载长度
    int qos;                     // 服务质量等级（0, 1, 2）
    bool retained;               // 保留消息标志
    bool inform_bool;            // 消息信息bool
    uint8_t inform_int;          // 消息信息整形
    uint32_t timestamp;           // 时间戳 (Unix时间戳，秒)
} mqtt_message_t;


typedef struct {
    // 初始化MQTT客户端
    int (*init)(void* instance, const mqtt_config_t* config);
    // 连接到MQTT代理
    int (*connect)(void* instance);
    // 断开MQTT连接
    int (*disconnect)(void* instance);
    // 发布消息
    int (*publish)(void* instance, const mqtt_message_t* message);
    // 订阅主题
    int (*subscribe)(void* instance, const char* topic, int qos);
    // 取消订阅
    int (*unsubscribe)(void* instance, const char* topic);
    // 获取连接状态
    mqtt_state_t (*get_state)(void* instance);
    // 设置消息接收回调
    void (*set_message_callback)(void* instance, mqtt_message_callback_t callback, void* context);
    // 设置状态变化回调
    void (*set_state_callback)(void* instance, mqtt_state_callback_t callback, void* context);
    // 销毁客户端实例
    void (*destroy)(void* instance);
} mqtt_client_interface_t;

// 定义MQTT客户端句柄
typedef struct {
    void* instance;                         // 具体实现实例
    const mqtt_client_interface_t* interface; // 接口指针
} mqtt_client_t;

// 创建MQTT客户端实例（默认使用MQTTAsync实现）
mqtt_client_t* mqtt_client_create(void);

// 创建指定配置的MQTT客户端实例
mqtt_client_t* mqtt_client_create_with_config(const mqtt_config_t* config);

// 创建模拟MQTT客户端实例（用于测试）
mqtt_client_t* mqtt_client_create_mock(const mqtt_config_t* config);

// 销毁MQTT客户端实例
void mqtt_client_destroy(mqtt_client_t* client);

// 全局初始化函数
int mqtt_platform_init(void);

// 全局清理函数
void mqtt_platform_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* MQTT_PLATFORM_H */