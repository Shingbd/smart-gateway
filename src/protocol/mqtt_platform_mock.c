#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "protocol/mqtt_platform.h"

// 平台相关头文件
#if !defined(_WIN32)
#include <unistd.h>
#else
#include <windows.h>
#endif

// 最大订阅主题数量
#define MAX_SUBSCRIPTIONS 10

// 模拟MQTT实现结构体
typedef struct {
    mqtt_config_t config;                // 配置信息
    mqtt_state_t state;                  // 当前状态
    mqtt_message_callback_t msg_callback; // 消息回调
    mqtt_state_callback_t state_callback; // 状态回调
    void* msg_context;                   // 消息回调上下文
    void* state_context;                 // 状态回调上下文
    bool initialized;                    // 初始化标志
    
    // 模拟订阅管理
    char* subscriptions[MAX_SUBSCRIPTIONS]; // 订阅的主题
    int subscription_qos[MAX_SUBSCRIPTIONS]; // 订阅的QoS
    int subscription_count;              // 订阅数量
} mqtt_mock_impl_t;

// 状态更新辅助函数
static void update_state(mqtt_mock_impl_t* impl, mqtt_state_t new_state) {
    impl->state = new_state;
    if (impl->state_callback) {
        impl->state_callback(new_state, impl->state_context);
    }
    printf("[模拟MQTT] 状态变更为: %d\n", new_state);
}

// 初始化函数实现
static int mqtt_mock_init(void* instance, const mqtt_config_t* config) {
    mqtt_mock_impl_t* impl = (mqtt_mock_impl_t*)instance;
    
    if (!impl || !config) {
        return -1;
    }
    
    // 保存配置信息
    memset(&impl->config, 0, sizeof(impl->config));
    if (config->broker_address) impl->config.broker_address = strdup(config->broker_address);
    if (config->client_id) impl->config.client_id = strdup(config->client_id);
    if (config->username) impl->config.username = strdup(config->username);
    if (config->password) impl->config.password = strdup(config->password);
    impl->config.keepalive_interval = config->keepalive_interval;
    impl->config.qos_level = config->qos_level;
    impl->config.clean_session = config->clean_session;
    
    // 初始化订阅
    impl->subscription_count = 0;
    memset(impl->subscriptions, 0, sizeof(impl->subscriptions));
    memset(impl->subscription_qos, 0, sizeof(impl->subscription_qos));
    
    impl->initialized = true;
    update_state(impl, MQTT_STATE_DISCONNECTED);
    
    printf("[模拟MQTT] 初始化成功，代理地址: %s, 客户端ID: %s\n", 
           impl->config.broker_address, impl->config.client_id);
    
    return 0;
}

// 连接函数实现
static int mqtt_mock_connect(void* instance) {
    mqtt_mock_impl_t* impl = (mqtt_mock_impl_t*)instance;
    
    if (!impl || !impl->initialized) {
        return -1;
    }
    
    if (impl->state == MQTT_STATE_CONNECTED) {
        return 0; // 已经连接
    }
    
    update_state(impl, MQTT_STATE_CONNECTING);
    
    // 模拟连接过程（延时一下）
#if defined(_WIN32)
    Sleep(100);
#else
    usleep(100000); // 100ms
#endif
    
    update_state(impl, MQTT_STATE_CONNECTED);
    printf("[模拟MQTT] 成功连接到代理\n");
    
    return 0;
}

// 断开连接函数实现
static int mqtt_mock_disconnect(void* instance) {
    mqtt_mock_impl_t* impl = (mqtt_mock_impl_t*)instance;
    
    if (!impl || !impl->initialized) {
        return -1;
    }
    
    if (impl->state != MQTT_STATE_CONNECTED) {
        return 0; // 没有连接或正在断开连接
    }
    
    update_state(impl, MQTT_STATE_DISCONNECTING);
    
    // 模拟断开连接过程
#if defined(_WIN32)
    Sleep(50);
#else
    usleep(50000); // 50ms
#endif
    
    update_state(impl, MQTT_STATE_DISCONNECTED);
    printf("[模拟MQTT] 成功断开连接\n");
    
    // 清除订阅
    for (int i = 0; i < impl->subscription_count; i++) {
        if (impl->subscriptions[i]) {
            free(impl->subscriptions[i]);
            impl->subscriptions[i] = NULL;
        }
    }
    impl->subscription_count = 0;
    
    return 0;
}

// 发布消息函数实现
static int mqtt_mock_publish(void* instance, const mqtt_message_t* message) {
    mqtt_mock_impl_t* impl = (mqtt_mock_impl_t*)instance;
    
    if (!impl || !impl->initialized || !message || !message->topic) {
        return -1;
    }
    
    if (impl->state != MQTT_STATE_CONNECTED) {
        printf("[模拟MQTT] 未连接，无法发布消息\n");
        return -2;
    }
    
    // 模拟发布消息
    printf("[模拟MQTT] 发布消息到主题: %s\n", message->topic);
    if (message->payload && message->payload_len > 0) {
        printf("[模拟MQTT] 消息内容: %.*s\n", (int)message->payload_len, (const char*)message->payload);
    }
    printf("[模拟MQTT] QoS: %d, 保留标志: %d\n", 
           message->qos >= 0 ? message->qos : impl->config.qos_level, message->retained);
    
    // 模拟消息环回（如果当前主题已被订阅）
    for (int i = 0; i < impl->subscription_count; i++) {
        if (impl->subscriptions[i] && strcmp(impl->subscriptions[i], message->topic) == 0) {
            printf("[模拟MQTT] 检测到主题自订阅，触发消息回调\n");
            if (impl->msg_callback) {
                impl->msg_callback(message->topic, message->payload, message->payload_len, impl->msg_context);
            }
            break;
        }
    }
    
    return 0;
}

// 订阅主题函数实现
static int mqtt_mock_subscribe(void* instance, const char* topic, int qos) {
    mqtt_mock_impl_t* impl = (mqtt_mock_impl_t*)instance;
    
    if (!impl || !impl->initialized || !topic) {
        return -1;
    }
    
    if (impl->state != MQTT_STATE_CONNECTED) {
        printf("[模拟MQTT] 未连接，无法订阅主题\n");
        return -2;
    }
    
    if (impl->subscription_count >= MAX_SUBSCRIPTIONS) {
        printf("[模拟MQTT] 订阅数量达到上限\n");
        return -3;
    }
    
    // 检查是否已订阅该主题
    for (int i = 0; i < impl->subscription_count; i++) {
        if (impl->subscriptions[i] && strcmp(impl->subscriptions[i], topic) == 0) {
            printf("[模拟MQTT] 主题 %s 已订阅，更新QoS为 %d\n", topic, qos);
            impl->subscription_qos[i] = qos;
            return 0;
        }
    }
    
    // 订阅新主题
    impl->subscriptions[impl->subscription_count] = strdup(topic);
    impl->subscription_qos[impl->subscription_count] = qos;
    impl->subscription_count++;
    
    printf("[模拟MQTT] 成功订阅主题: %s, QoS: %d\n", topic, qos);
    
    return 0;
}

// 取消订阅函数实现
static int mqtt_mock_unsubscribe(void* instance, const char* topic) {
    mqtt_mock_impl_t* impl = (mqtt_mock_impl_t*)instance;
    
    if (!impl || !impl->initialized || !topic) {
        return -1;
    }
    
    if (impl->state != MQTT_STATE_CONNECTED) {
        printf("[模拟MQTT] 未连接，无法取消订阅\n");
        return -2;
    }
    
    // 查找并取消订阅
    for (int i = 0; i < impl->subscription_count; i++) {
        if (impl->subscriptions[i] && strcmp(impl->subscriptions[i], topic) == 0) {
            free(impl->subscriptions[i]);
            
            // 移动后续订阅
            if (i < impl->subscription_count - 1) {
                impl->subscriptions[i] = impl->subscriptions[impl->subscription_count - 1];
                impl->subscription_qos[i] = impl->subscription_qos[impl->subscription_count - 1];
            }
            
            // 清空最后一个位置
            impl->subscriptions[impl->subscription_count - 1] = NULL;
            impl->subscription_count--;
            
            printf("[模拟MQTT] 成功取消订阅主题: %s\n", topic);
            return 0;
        }
    }
    
    printf("[模拟MQTT] 未找到订阅的主题: %s\n", topic);
    return -3;
}

// 获取状态函数实现
static mqtt_state_t mqtt_mock_get_state(void* instance) {
    mqtt_mock_impl_t* impl = (mqtt_mock_impl_t*)instance;
    if (!impl) {
        return MQTT_STATE_ERROR;
    }
    return impl->state;
}

// 设置消息回调函数实现
static void mqtt_mock_set_message_callback(void* instance, mqtt_message_callback_t callback, void* context) {
    mqtt_mock_impl_t* impl = (mqtt_mock_impl_t*)instance;
    if (impl) {
        impl->msg_callback = callback;
        impl->msg_context = context;
        printf("[模拟MQTT] 设置消息回调\n");
    }
}

// 设置状态回调函数实现
static void mqtt_mock_set_state_callback(void* instance, mqtt_state_callback_t callback, void* context) {
    mqtt_mock_impl_t* impl = (mqtt_mock_impl_t*)instance;
    if (impl) {
        impl->state_callback = callback;
        impl->state_context = context;
        printf("[模拟MQTT] 设置状态回调\n");
    }
}

// 销毁函数实现
static void mqtt_mock_destroy(void* instance) {
    mqtt_mock_impl_t* impl = (mqtt_mock_impl_t*)instance;
    if (!impl) {
        return;
    }
    
    // 清除订阅
    for (int i = 0; i < impl->subscription_count; i++) {
        if (impl->subscriptions[i]) {
            free(impl->subscriptions[i]);
        }
    }
    
    // 释放配置信息
    if (impl->config.broker_address) free((void*)impl->config.broker_address);
    if (impl->config.client_id) free((void*)impl->config.client_id);
    if (impl->config.username) free((void*)impl->config.username);
    if (impl->config.password) free((void*)impl->config.password);
    
    // 释放实例
    free(impl);
    
    printf("[模拟MQTT] 销毁成功\n");
}

// 模拟实现的接口表
static const mqtt_client_interface_t mqtt_mock_interface = {
    .init = mqtt_mock_init,
    .connect = mqtt_mock_connect,
    .disconnect = mqtt_mock_disconnect,
    .publish = mqtt_mock_publish,
    .subscribe = mqtt_mock_subscribe,
    .unsubscribe = mqtt_mock_unsubscribe,
    .get_state = mqtt_mock_get_state,
    .set_message_callback = mqtt_mock_set_message_callback,
    .set_state_callback = mqtt_mock_set_state_callback,
    .destroy = mqtt_mock_destroy
};

// 创建模拟MQTT客户端实例
mqtt_client_t* mqtt_mock_client_create(const mqtt_config_t* config) {
    mqtt_client_t* client = NULL;
    mqtt_mock_impl_t* impl = NULL;
    
    // 分配客户端和实现实例内存
    client = (mqtt_client_t*)malloc(sizeof(mqtt_client_t));
    if (!client) {
        return NULL;
    }
    
    impl = (mqtt_mock_impl_t*)malloc(sizeof(mqtt_mock_impl_t));
    if (!impl) {
        free(client);
        return NULL;
    }
    
    // 初始化实现实例
    memset(impl, 0, sizeof(mqtt_mock_impl_t));
    impl->state = MQTT_STATE_DISCONNECTED;
    impl->msg_callback = NULL;
    impl->state_callback = NULL;
    impl->msg_context = NULL;
    impl->state_context = NULL;
    impl->initialized = false;
    impl->subscription_count = 0;
    
    // 设置客户端
    client->instance = impl;
    client->interface = &mqtt_mock_interface;
    
    // 如果提供了配置，则进行初始化
    if (config && client->interface->init) {
        if (client->interface->init(impl, config) != 0) {
            free(impl);
            free(client);
            return NULL;
        }
    }
    
    printf("[模拟MQTT] 客户端创建成功\n");
    return client;
}

// 导出模拟客户端创建函数，用于测试
mqtt_client_t* mqtt_client_create_mock(const mqtt_config_t* config) {
    return mqtt_mock_client_create(config);
}