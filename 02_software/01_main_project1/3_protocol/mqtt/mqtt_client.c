#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mqtt_client.h"
#include "MQTTAsync.h"
#include "../../2_untils/log/log.h"

// 平台相关头文件
#if !defined(_WIN32)
#include <unistd.h>
#else
#include <windows.h>
#endif

// 使用头文件中定义的结构体

// MQTTAsync实现结构体
typedef struct {
    MQTTAsync client;                    // MQTTAsync客户端实例
    mqtt_config_t config;                // 配置信息
    mqtt_state_t state;                  // 当前状态
    mqtt_message_callback_t msg_callback; // 消息回调
    mqtt_state_callback_t state_callback; // 状态回调
    void* msg_context;                   // 消息回调上下文
    void* state_context;                 // 状态回调上下文
    bool initialized;                    // 初始化标志
} mqtt_async_impl_t;

// 状态更新辅助函数
static void update_state(mqtt_async_impl_t* impl, mqtt_state_t new_state) {
    impl->state = new_state;
    if (impl->state_callback) {
        impl->state_callback(new_state, impl->state_context);
    }
}

// 连接回调函数
static void on_connect_success(void* context, MQTTAsync_successData* response) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)context;
    LOG_INFO("MQTT连接成功");
    update_state(impl, MQTT_STATE_CONNECTED);
}

static void on_connect_failure(void* context, MQTTAsync_failureData* response) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)context;
    LOG_ERROR("MQTT连接失败，错误码: %d\n", response->code);
    update_state(impl, MQTT_STATE_ERROR);
}

// 断开连接回调函数
static void on_disconnect_success(void* context, MQTTAsync_successData* response) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)context;
    LOG_INFO("MQTT断开连接成功\n");
    update_state(impl, MQTT_STATE_DISCONNECTED);
}

static void on_disconnect_failure(void* context, MQTTAsync_failureData* response) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)context;
    LOG_ERROR("MQTT断开连接失败，错误码: %d\n", response->code);
    update_state(impl, MQTT_STATE_ERROR);
}

// 连接丢失回调函数
static void on_connection_lost(void* context, char* cause) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)context;
    LOG_ERROR("MQTT连接丢失\n");
    if (cause) {
        LOG_TRACE("    原因: %s\n", cause);
    }
    update_state(impl, MQTT_STATE_DISCONNECTED);
    
    // 尝试重连
    LOG_TRACE("正在重连...\n");
    update_state(impl, MQTT_STATE_CONNECTING);
    MQTTAsync_connectOptions conn_opts = MQTTAsync_connectOptions_initializer;
    conn_opts.keepAliveInterval = impl->config.keepalive_interval;
    conn_opts.cleansession = impl->config.clean_session;
    conn_opts.onSuccess = on_connect_success;
    conn_opts.onFailure = on_connect_failure;
    conn_opts.context = impl;
    
    MQTTAsync_connect(impl->client, &conn_opts);
}

// 消息到达回调函数
static int on_message_arrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)context;
    
    // 调用用户注册的回调函数
    if (impl->msg_callback) {
        impl->msg_callback(topicName, message->payload, message->payloadlen, impl->msg_context);
    }
    
    MQTTAsync_freeMessage(&message);
    MQTTAsync_free(topicName);
    return 1;
}

// 发布消息成功回调
static void on_publish_success(void* context, MQTTAsync_successData* response) {
    LOG_INFO("MQTT消息发布成功，令牌: %d\n", response->token);
}

static void on_publish_failure(void* context, MQTTAsync_failureData* response) {
    LOG_INFO("MQTT消息发布失败，令牌: %d, 错误码: %d\n", response->token, response->code);
}

// 订阅成功回调
static void on_subscribe_success(void* context, MQTTAsync_successData* response) {
    LOG_INFO("MQTT订阅成功\n");
}

static void on_subscribe_failure(void* context, MQTTAsync_failureData* response) {
    LOG_INFO("MQTT订阅失败，错误码: %d\n", response->code);
}

// 取消订阅成功回调
static void on_unsubscribe_success(void* context, MQTTAsync_successData* response) {
    LOG_INFO("MQTT取消订阅成功\n");
}

static void on_unsubscribe_failure(void* context, MQTTAsync_failureData* response) {
    LOG_INFO("MQTT取消订阅失败，错误码: %d\n", response->code);
}

// 初始化函数实现
static int mqtt_async_init(void* instance, const mqtt_config_t* config) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)instance;
    int rc = 0;
    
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
    
    // 创建MQTT客户端
    rc = MQTTAsync_create(&impl->client, impl->config.broker_address, 
                         impl->config.client_id, MQTTCLIENT_PERSISTENCE_NONE, NULL);
    if (rc != MQTTASYNC_SUCCESS) {
        LOG_ERROR("创建MQTT客户端失败，返回码: %d\n", rc);
        return rc;
    }
    
    // 设置回调函数
    rc = MQTTAsync_setCallbacks(impl->client, impl, on_connection_lost, 
                               on_message_arrived, NULL);
    if (rc != MQTTASYNC_SUCCESS) {
        LOG_ERROR("设置MQTT回调失败，返回码: %d\n", rc);
        MQTTAsync_destroy(&impl->client);
        return rc;
    }
    
    impl->initialized = true;
    update_state(impl, MQTT_STATE_DISCONNECTED);
    
    return 0;
}

// 连接函数实现
static int mqtt_async_connect(void* instance) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)instance;
    MQTTAsync_connectOptions conn_opts = MQTTAsync_connectOptions_initializer;
    int rc = 0;
    
    if (!impl || !impl->initialized) {
        return -1;
    }
    
    if (impl->state == MQTT_STATE_CONNECTED) {
        return 0; // 已经连接
    }
    
    update_state(impl, MQTT_STATE_CONNECTING);
    
    // 配置连接选项
    conn_opts.keepAliveInterval = impl->config.keepalive_interval;
    conn_opts.cleansession = impl->config.clean_session;
    conn_opts.onSuccess = on_connect_success;
    conn_opts.onFailure = on_connect_failure;
    conn_opts.context = impl;
    
    // 设置用户名和密码（如果有）
    if (impl->config.username) {
        conn_opts.username = impl->config.username;
        conn_opts.password = impl->config.password;
    }
    
    // 发起连接
    rc = MQTTAsync_connect(impl->client, &conn_opts);
    if (rc != MQTTASYNC_SUCCESS) {
        LOG_ERROR("连接MQTT代理失败，返回码: %d\n", rc);
        update_state(impl, MQTT_STATE_ERROR);
        return rc;
    }
    
    return 0;
}

// 断开连接函数实现
static int mqtt_async_disconnect(void* instance) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)instance;
    MQTTAsync_disconnectOptions disc_opts = MQTTAsync_disconnectOptions_initializer;
    int rc = 0;
    
    if (!impl || !impl->initialized || impl->client == NULL) {
        return -1;
    }
    
    if (impl->state != MQTT_STATE_CONNECTED) {
        return 0; // 没有连接或正在断开连接
    }
    
    update_state(impl, MQTT_STATE_DISCONNECTING);
    
    // 配置断开连接选项
    disc_opts.onSuccess = on_disconnect_success;
    disc_opts.onFailure = on_disconnect_failure;
    disc_opts.context = impl;
    disc_opts.timeout = 1000;
    
    // 发起断开连接
    rc = MQTTAsync_disconnect(impl->client, &disc_opts);
    if (rc != MQTTASYNC_SUCCESS) {
        printf("断开MQTT连接失败，返回码: %d\n", rc);
        update_state(impl, MQTT_STATE_ERROR);
        return rc;
    }
    
    return 0;
}

// 发布消息函数实现
static int mqtt_async_publish(void* instance, const mqtt_message_t* message) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)instance;
    MQTTAsync_responseOptions opts = MQTTAsync_responseOptions_initializer;
    MQTTAsync_message pubmsg = MQTTAsync_message_initializer;
    int rc = 0;
    
    if (!impl || !impl->initialized || !message || !message->topic) {
        return -1;
    }
    
    if (impl->state != MQTT_STATE_CONNECTED) {
        printf("MQTT未连接，无法发布消息\n");
        return -2;
    }
    
    // 配置响应选项
    opts.onSuccess = on_publish_success;
    opts.onFailure = on_publish_failure;
    opts.context = impl;
    
    // 配置发布消息
    pubmsg.payload = (void*)message->payload;
    pubmsg.payloadlen = message->payload_len;
    pubmsg.qos = message->qos >= 0 ? message->qos : impl->config.qos_level;
    pubmsg.retained = message->retained;
    
    // 发送消息
    rc = MQTTAsync_sendMessage(impl->client, message->topic, &pubmsg, &opts);
    if (rc != MQTTASYNC_SUCCESS) {
        printf("发送MQTT消息失败，返回码: %d\n", rc);
        return rc;
    }
    
    return 0;
}

// 订阅主题函数实现
static int mqtt_async_subscribe(void* instance, const char* topic, int qos) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)instance;
    MQTTAsync_responseOptions opts = MQTTAsync_responseOptions_initializer;
    int rc = 0;
    
    if (!impl || !impl->initialized || !topic) {
        return -1;
    }
    
    if (impl->state != MQTT_STATE_CONNECTED) {
        printf("MQTT未连接，无法订阅主题\n");
        return -2;
    }
    
    // 配置响应选项
    opts.onSuccess = on_subscribe_success;
    opts.onFailure = on_subscribe_failure;
    opts.context = impl;
    
    // 订阅主题
    rc = MQTTAsync_subscribe(impl->client, topic, qos >= 0 ? qos : impl->config.qos_level, &opts);
    if (rc != MQTTASYNC_SUCCESS) {
        printf("订阅MQTT主题失败，返回码: %d\n", rc);
        return rc;
    }
    
    return 0;
}

// 取消订阅函数实现
static int mqtt_async_unsubscribe(void* instance, const char* topic) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)instance;
    MQTTAsync_responseOptions opts = MQTTAsync_responseOptions_initializer;
    int rc = 0;
    
    if (!impl || !impl->initialized || !topic) {
        return -1;
    }
    
    if (impl->state != MQTT_STATE_CONNECTED) {
        printf("MQTT未连接，无法取消订阅\n");
        return -2;
    }
    
    // 配置响应选项
    opts.onSuccess = on_unsubscribe_success;
    opts.onFailure = on_unsubscribe_failure;
    opts.context = impl;
    
    // 取消订阅
    rc = MQTTAsync_unsubscribe(impl->client, topic, &opts);
    if (rc != MQTTASYNC_SUCCESS) {
        printf("取消订阅MQTT主题失败，返回码: %d\n", rc);
        return rc;
    }
    
    return 0;
}

// 获取状态函数实现
static mqtt_state_t mqtt_async_get_state(void* instance) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)instance;
    if (!impl) {
        return MQTT_STATE_ERROR;
    }
    return impl->state;
}

// 设置消息回调函数实现
static void mqtt_async_set_message_callback(void* instance, const mqtt_message_callback_t callback, void* context) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)instance;
    if (impl) {
        impl->msg_callback = callback;
        impl->msg_context = context;
    }
}

// 设置状态回调函数实现
static void mqtt_async_set_state_callback(void* instance, mqtt_state_callback_t callback, void* context) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)instance;
    if (impl) {
        impl->state_callback = callback;
        impl->state_context = context;
    }
}

// 销毁函数实现
static void mqtt_async_destroy(void* instance) {
    mqtt_async_impl_t* impl = (mqtt_async_impl_t*)instance;
    if (!impl) {
        return;
    }
    
    // 断开连接（如果已连接）
    if (impl->initialized && impl->client != NULL) {
        MQTTAsync_disconnectOptions disc_opts = MQTTAsync_disconnectOptions_initializer;
    disc_opts.timeout = 1000;
        MQTTAsync_disconnect(impl->client, &disc_opts);
        MQTTAsync_destroy(&impl->client);
    }
    
    // 释放配置信息
    if (impl->config.broker_address) free((void*)impl->config.broker_address);
    if (impl->config.client_id) free((void*)impl->config.client_id);
    if (impl->config.username) free((void*)impl->config.username);
    if (impl->config.password) free((void*)impl->config.password);
    
    // 释放实例
    free(impl);
}

// MQTTAsync实现的接口表
static const mqtt_client_interface_t mqtt_async_interface = {
    .init = mqtt_async_init,
    .connect = mqtt_async_connect,
    .disconnect = mqtt_async_disconnect,
    .publish = mqtt_async_publish,
    .subscribe = mqtt_async_subscribe,
    .unsubscribe = mqtt_async_unsubscribe,
    .get_state = mqtt_async_get_state,
    .set_message_callback = mqtt_async_set_message_callback,
    .set_state_callback = mqtt_async_set_state_callback,
    .destroy = mqtt_async_destroy
};

// 创建MQTT客户端实例
mqtt_client_t* mqtt_client_create(void) {
    // 默认配置
    mqtt_config_t default_config = {
        .broker_address = "bemfa.com:9501",
        .client_id = "b0e71a2c1fe1438198dda58d71e89611",
        .username = NULL,
        .password = NULL,
        .keepalive_interval = 20,
        .qos_level = 1,
        .clean_session = true
    };
    
    return mqtt_client_create_with_config(&default_config);
}

// 创建指定配置的MQTT客户端实例
mqtt_client_t* mqtt_client_create_with_config(const mqtt_config_t* config) {
    mqtt_client_t* client = NULL;
    mqtt_async_impl_t* impl = NULL;
    
    // 分配客户端和实现实例内存
    client = (mqtt_client_t*)malloc(sizeof(mqtt_client_t));
    if (!client) {
        return NULL;
    }
    
    impl = (mqtt_async_impl_t*)malloc(sizeof(mqtt_async_impl_t));
    if (!impl) {
        free(client);
        return NULL;
    }
    
    // 初始化实现实例
    memset(impl, 0, sizeof(mqtt_async_impl_t));
    impl->client = NULL;
    impl->state = MQTT_STATE_DISCONNECTED;
    impl->msg_callback = NULL;
    impl->state_callback = NULL;
    impl->msg_context = NULL;
    impl->state_context = NULL;
    impl->initialized = false;
    
    // 设置客户端
    client->instance = impl;
    client->interface = &mqtt_async_interface;
    
    // 如果提供了配置，则进行初始化
    if (config && client->interface->init) {
        if (client->interface->init(impl, config) != 0) {
            free(impl);
            free(client);
            return NULL;
        }
    }
    
    return client;
}

// 销毁MQTT客户端实例
void mqtt_client_destroy(mqtt_client_t* client) {
    if (!client) {
        return;
    }
    
    // 调用实现的销毁函数
    if (client->interface && client->interface->destroy) {
        client->interface->destroy(client->instance);
    }
    
    // 释放客户端结构
    free(client);
}

// 全局初始化函数
int mqtt_platform_init(void) {
    // 可以在这里执行全局初始化工作，可以初始化共享资源，比如线程池，内存池等
    printf("MQTT平台层初始化成功\n");
    return 0;
}

// 全局清理函数
void mqtt_platform_deinit(void) {
    // 可以在这里执行全局清理工作
    printf("MQTT平台层清理成功\n");
}