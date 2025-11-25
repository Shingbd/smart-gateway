#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "protocol/mqtt_platform.h"
#include <signal.h>
#include "usart.h"
#include <fcntl.h>
#include <pthread.h>

// 静态全局上下文，用于在信号处理函数中安全访问资源
static struct {
    volatile sig_atomic_t exit_flag;  // 用于安全地从信号处理函数设置退出标志
} g_signal_context = {0};

// 函数宣称
static void signal_handler(int sig);
static void *mqtt_service(void *arg);


// 简单的MQTT状态回调处理
void mqtt_state_change_handler(mqtt_state_t state, void* context) {
    switch (state) {
        case MQTT_STATE_CONNECTED:
            // printf("MQTT已成功连接\n");
            break;
        case MQTT_STATE_DISCONNECTED:
            printf("MQTT已断开连接\n");
            break;
        case MQTT_STATE_ERROR:
            printf("MQTT发生错误\n");
            break;
        default:
            break;
    }
}

// 简单的MQTT消息回调处理
void mqtt_message_received_handler(const char* topic, const void* payload, size_t payload_len, void* context) {
    printf("收到消息 - 主题: %s\n", topic);
    printf("消息内容: %.*s\n", (int)payload_len, (const char*)payload);
}

int main(int argc, char const *argv[])
{
    printf("智能家居网关启动\n");

    pthread_t mqtt_tid;
    int mqtt_ret = pthread_create(&mqtt_tid, NULL, mqtt_service, NULL);

    // 使用sigaction替代signal，更安全和可移植    
    struct sigaction sa;
    sa.sa_handler = signal_handler;
    sa.sa_flags = 0;
    sigemptyset(&sa.sa_mask);
    
    if (sigaction(SIGINT, &sa, NULL) != 0) {
        perror("sigaction");
        exit(-1);
    }
        
    //主循环
    while(!g_signal_context.exit_flag){

    }
    sleep(3);
    printf("主线程退出\r\n");
}

static void *mqtt_service(void *arg) {
     // 平台初始化
    if (mqtt_platform_init() != 0) {
        printf("MQTT平台初始化失败\n");
        return NULL;
    }
    
    // 创建MQTT客户端
    mqtt_client_t *client = mqtt_client_create();
    if (client == NULL) {
        printf("MQTT客户端创建失败\n");
        mqtt_platform_deinit();
        return NULL;
    }
    
    client->interface->set_message_callback(client->instance, mqtt_message_received_handler, NULL);
    client->interface->set_state_callback(client->instance, mqtt_state_change_handler, NULL);
    if (client->interface->connect(client->instance) != 0) {
        printf("MQTT连接失败\n");
        mqtt_client_destroy(client);
        mqtt_platform_deinit();
        return NULL;
    }
    sleep(2); // 等待连接稳定
    // 订阅主题
    if (client->interface->subscribe(client->instance, "tspi0", 1) != 0) {
        printf("订阅主题失败\n");
    }
    
    // 主循环
    char payload[100];
    // 准备消息
    mqtt_message_t message_led1 = {
        .topic = "zigbee2mqtt",
        .payload = payload,
        .qos = 1,
        .retained = false,
        .inform_bool = false,
    };

    mqtt_message_t message_fan1 = {
        .topic = "mqtt",
        .payload = payload,
        .qos = 1,
        .retained = false,
        .inform_bool = false,
    };
    while(!g_signal_context.exit_flag) {
        // 生成消息
        snprintf(payload, sizeof(payload), "{\"fan1\", %d}" , message_fan1.inform_bool);
        message_fan1.payload_len = strlen(payload);
        
        // 发布消息
        if (client->interface->publish(client->instance, &message_fan1) != 0) {
            printf("消息发布失败\n");
        }

        // 生成消息
        snprintf(payload, sizeof(payload), "{\"led1\", %d}" , message_led1.inform_bool);
        message_led1.payload_len = strlen(payload);
        
        // 发布消息
        if (client->interface->publish(client->instance, &message_led1) != 0) {
            printf("消息发布失败\n");
        }




        sleep(2); // 5秒发送一次消息
    }    

    // 退出循环后，在主线程中安全地清理资源
    printf("正在清理资源...\n");
    if (client != NULL) {
        // 可以先尝试优雅断开连接
        client->interface->disconnect(client->instance);
        // 销毁客户端
        mqtt_client_destroy(client);
        client = NULL;
    }
    // 平台反初始化
    mqtt_platform_deinit();
    printf("资源清理完成，程序退出\n");
    return NULL;
}



static void signal_handler(int sig) {
    printf("收到信号 %d，正在设置退出标志...\n", sig);
    // 在信号处理函数中只设置标志位，不进行复杂操作
    g_signal_context.exit_flag = 1;
}