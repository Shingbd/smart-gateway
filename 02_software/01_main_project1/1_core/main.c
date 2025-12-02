#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "mqtt_platform.h"
#include <signal.h>
#include "usart.h"
#include <fcntl.h>
#include <pthread.h>
#include "log.h"
#include "platform_linux.h"

// 静态全局上下文，用于在信号处理函数中安全访问资源
static volatile sig_atomic_t g_exit_flag = 0;  // 简化为全局变量避免内存对齐问题

// static void signal_handler(int sig) {
//     printf("收到信号 %d - 设置退出标志\n", sig);
//     g_exit_flag = 1;  // 使用修复后的全局变量
// }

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
    printf("程序启动 - PID: %d\n", getpid());

    pthread_t mqtt_tid;
    int mqtt_ret = pthread_create(&mqtt_tid, NULL, mqtt_service, NULL);


    // 注册日志平台接口
    if (log_register_platform(get_linux_platform_interface()) != 0) {
        fprintf(stderr, "Failed to register platform interface\n");
        return -1;
    }

    // 配置日志系统
    log_config_t config = {
        .min_level = LOG_LEVEL_DEBUG,  // 设置为DEBUG级别以查看更多日志
        .output_mask = LOG_OUTPUT_CONSOLE | LOG_OUTPUT_FILE,
        .buffer_size = 8192,  // 增大缓冲区以获得更好的性能
        .log_filename = "gateway_demo.log",
        .max_file_size = 5 * 1024 * 1024, // 5MB
        .max_backup_count = 3,
        .syslog_server = "127.0.0.1",
        .syslog_port = 514,
        .writer_thread_priority = 0,
        .batch_size = 50
    };

    // // 初始化日志系统
    if (log_system_init(&config) != 0) {
        fprintf(stderr, "Failed to initialize log system\n");
        return -1;
    }

    LOG_INFO("程序启动");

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
    printf("进入主循环 - 等待退出信号...\n");
    while(!g_exit_flag){  // 使用修复后的全局变量
        sleep(1);  // 减少CPU使用率
    }
    printf("收到退出信号，主循环结束\n");
    sleep(2);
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
    while(!g_exit_flag) {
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
    printf("收到信号 %d - signal_handler地址: %p, g_signal_context地址: %p\n", sig, (void*)&g_exit_flag, (void*)&g_exit_flag);
    // 在信号处理函数中只设置标志位，不进行复杂操作
    g_exit_flag = 1;
}