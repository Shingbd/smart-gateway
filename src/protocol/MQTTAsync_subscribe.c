#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mqtt.h"
#include "MQTTAsync.h"
#include "stdint.h"

// 保持原有宏定义和全局变量
#define ADDRESS     "bemfa.com:9501"
#define clientsID    "b0e71a2c1fe1438198dda58d71e89611"
#define TOPIC       "tspi0"
#define PAYLOAD     "Hello World!"
#define QOS         1
#define TIMEOUT     10000L

int disc_finisheds = 0;
int subscribed = 0;
int finisheds = 0;
int thread_running = 0;  // 线程运行状态标记
pthread_t mqtt_thread;   // MQTT线程句柄
MQTTAsync clients;
pthread_mutex_t mqtt_mutex = PTHREAD_MUTEX_INITIALIZER;  // 线程互斥锁

// 保持原有回调函数实现（onConnects、onConnectsFailure等）
void onConnects(void* context, MQTTAsync_successData* response);
void onConnectsFailure(void* context, MQTTAsync_failureData* response);

void connlosts(void *context, char *cause)
{
    MQTTAsync clients = (MQTTAsync)context;
    MQTTAsync_connectOptions conn_opts = MQTTAsync_connectOptions_initializer;
    int rc;

    printf("\nConnection lost\n");
    if (cause)
        printf("     cause: %s\n", cause);

    printf("Reconnecting\n");
    conn_opts.keepAliveInterval = 20;
    conn_opts.cleansession = 1;
    conn_opts.onSuccess = onConnects;
    conn_opts.onFailure = onConnectsFailure;
    if ((rc = MQTTAsync_connect(clients, &conn_opts)) != MQTTASYNC_SUCCESS)
    {
        printf("Failed to start connect, return code %d\n", rc);
        finisheds = 1;
    }
}

int msgarrvd(void *context, char *topicName, int topicLen, MQTTAsync_message *message)
{
    printf("Message arrived\n");
    printf("     topic: %s\n", topicName);
    printf("   message: %.*s\n", message->payloadlen, (char*)message->payload);
    MQTTAsync_freeMessage(&message);
    MQTTAsync_free(topicName);
    return 1;
}

void onDisconnectsFailures(void* context, MQTTAsync_failureData* response)
{
    printf("Disconnect failed, rc %d\n", response->code);
    disc_finisheds = 1;
}

void onDisconnects(void* context, MQTTAsync_successData* response)
{
    printf("Successful disconnection\n");
    disc_finisheds = 1;
}

void onSubscribe(void* context, MQTTAsync_successData* response)
{
    printf("Subscribe succeeded\n");
    subscribed = 1;
}

void onSubscribeFailure(void* context, MQTTAsync_failureData* response)
{
    printf("Subscribe failed, rc %d\n", response->code);
    finisheds = 1;
}

void onConnectsFailure(void* context, MQTTAsync_failureData* response)
{
    printf("Connect failed, rc %d\n", response->code);
    finisheds = 1;
}

void onConnects(void* context, MQTTAsync_successData* response)
{
    MQTTAsync clients = (MQTTAsync)context;
    MQTTAsync_responseOptions opts = MQTTAsync_responseOptions_initializer;
    int rc;

    printf("Successful connection\n");

    printf("Subscribing to topic %s\nfor clients %s using QoS%d\n\n"
           "Press Q<Enter> to quit\n\n", TOPIC, clientsID, QOS);
    opts.onSuccess = onSubscribe;
    opts.onFailure = onSubscribeFailure;
    opts.context = clients;
    if ((rc = MQTTAsync_subscribe(clients, TOPIC, QOS, &opts)) != MQTTASYNC_SUCCESS)
    {
        printf("Failed to start subscribe, return code %d\n", rc);
        finisheds = 1;
    }
}

void onSendSuccess(void* context, MQTTAsync_successData* response)
{
    printf("Message sent successfully\n");
}

// 新增：消息发送失败回调
void onSendFailure(void* context, MQTTAsync_failureData* response)
{
    printf("Message send failed, error code: %d\n", response->code);
}


// MQTT线程主函数
void* mqtt_thread_func(void* arg)
{
    MQTTAsync_connectOptions conn_opts = MQTTAsync_connectOptions_initializer;
    MQTTAsync_disconnectOptions disc_opts = MQTTAsync_disconnectOptions_initializer;
    int rc = EXIT_SUCCESS;

    thread_running = 1;
    finisheds = 0;
    subscribed = 0;
    disc_finisheds = 0;

    printf("MQTT thread started\n");

    // 创建MQTT客户端
    if ((rc = MQTTAsync_create(&clients, ADDRESS, clientsID, MQTTCLIENT_PERSISTENCE_NONE, NULL))
        != MQTTASYNC_SUCCESS)
    {
        printf("Failed to create clients, return code %d\n", rc);
        rc = EXIT_FAILURE;
        goto exit;
    }

    // 设置回调函数
    if ((rc = MQTTAsync_setCallbacks(clients, clients, connlosts, msgarrvd, NULL)) != MQTTASYNC_SUCCESS)
    {
        printf("Failed to set callbacks, return code %d\n", rc);
        rc = EXIT_FAILURE;
        goto destroy_clients;
    }

    // 配置连接选项
    conn_opts.keepAliveInterval = 20;
    conn_opts.cleansession = 1;
    conn_opts.onSuccess = onConnects;
    conn_opts.onFailure = onConnectsFailure;
    conn_opts.context = clients;

    // 发起连接
    if ((rc = MQTTAsync_connect(clients, &conn_opts)) != MQTTASYNC_SUCCESS)
    {
        printf("Failed to start connect, return code %d\n", rc);
        rc = EXIT_FAILURE;
        goto destroy_clients;
    }

    // 等待订阅完成或出错
    while (!subscribed && !finisheds)
    {
        #if defined(_WIN32)
            Sleep(100);
        #else
            usleep(100000);  // 100ms
        #endif
    }

    // 主循环：保持线程运行直到收到退出信号
    while (!finisheds)
    {
        #if defined(_WIN32)
            Sleep(100);
        #else
            usleep(100000);  // 100ms
        #endif
    }

    // 断开连接
    disc_opts.onSuccess = onDisconnects;
    disc_opts.onFailure = onDisconnectsFailures;
    if ((rc = MQTTAsync_disconnect(clients, &disc_opts)) != MQTTASYNC_SUCCESS)
    {
        printf("Failed to start disconnect, return code %d\n", rc);
        rc = EXIT_FAILURE;
    }
    else
    {
        // 等待断开连接完成
        while (!disc_finisheds)
        {
            #if defined(_WIN32)
                Sleep(100);
            #else
                usleep(100000);
            #endif
        }
    }

destroy_clients:
    MQTTAsync_destroy(&clients);
exit:
    thread_running = 0;
    printf("MQTT thread exited\n");
    return (void*)(intptr_t)rc;
}


// 启动MQTT线程的函数
int start_mqtt_thread()
{
    if (thread_running)
    {
        printf("MQTT thread is already running\n");
        return -1;
    }
    int rc = pthread_create(&mqtt_thread, NULL, mqtt_thread_func, NULL);
    if (rc != 0)
    {
        printf("Failed to create MQTT thread, error: %d\n", rc);
        return rc;
    }
    return 0;
}

// 停止MQTT线程的函数
int stop_mqtt_thread()
{
    if (!thread_running)
    {
        printf("MQTT thread is not running\n");
        return -1;
    }
    finisheds = 1;  // 触发线程退出逻辑
    void* ret_val;
    pthread_join(mqtt_thread, &ret_val);  // 等待线程结束
    return (int)(intptr_t)ret_val;
}



