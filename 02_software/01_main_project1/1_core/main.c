#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "mqtt_client.h"
#include "device_manage.h"
#include "mqtt_discovery.h"
#include <signal.h>
#include "usart.h"
#include <fcntl.h>
#include <pthread.h>
#include "log.h"
#include "platform_linux.h"

// 静态全局上下文，用于在信号处理函数中安全访问资源
static volatile sig_atomic_t g_exit_flag = 0;  // 简化为全局变量避免内存对齐问题
static device_manager_t *g_device_manager = NULL;
static mqtt_discovery_t g_mqtt_discovery;



// 函数宣称
static void signal_handler(int sig);
static void *mqtt_service(void *arg);


// 简单的MQTT状态回调处理
void mqtt_state_change_handler(mqtt_state_t state, void* context) {
    switch (state) {
        case MQTT_STATE_CONNECTED:
            LOG_INFO("MQTT已成功连接");
            break;
        case MQTT_STATE_DISCONNECTED:
            LOG_INFO("MQTT已断开连接");
            break;
        case MQTT_STATE_ERROR:
            LOG_ERROR("MQTT发生错误");
            break;
        default:
            break;
    }
}

// 简单的MQTT消息回调处理（发现消息在回调内仅做轻量解析并幂等入表，无慢I/O）
void mqtt_message_received_handler(const char* topic, const char* payload, int payload_len, void* context) {
    mqtt_discovery_t *discovery = (mqtt_discovery_t *)context;
    if (discovery != NULL && topic != NULL && payload_len >= 0) {
        uint32_t dev_id = 0;
        bool created = false;
        mqtt_discovery_result_t res = mqtt_discovery_handle_message(
            discovery, topic, payload, (size_t)payload_len, &dev_id, &created);
        if (res == MQTT_DISCOVERY_OK) {
            LOG_INFO("MQTT设备发现%s - topic=%s, device_id=%u",
                     created ? "新入表" : "去重更新", topic, dev_id);
            return;
        }
        if (res == MQTT_DISCOVERY_REMOVED) {
            LOG_INFO("MQTT设备发现清除(离线) - topic=%s", topic);
            return;
        }
        if (res != MQTT_DISCOVERY_IGNORED) {
            LOG_WARN("MQTT设备发现消息解析失败 - topic=%s, reason=%s",
                     topic, mqtt_discovery_result_to_string(res));
            return;
        }
    }

    LOG_INFO("收到消息 - 主题: %s", topic ? topic : "(null)");
    if (payload != NULL && payload_len > 0) {
        LOG_INFO("消息内容: %.*s", payload_len, payload);
    }
}

int main(int argc, char const *argv[])
{


    // 初始化设备管理器与 MQTT 约定层自动发现模块（默认开启，前缀 homeassistant）
    g_device_manager = (device_manager_t *)malloc(sizeof(device_manager_t));
    if (g_device_manager == NULL || device_manager_init(g_device_manager) != DEVICE_OK) {
        fprintf(stderr, "Failed to initialize device manager\n");
        free(g_device_manager);
        g_device_manager = NULL;
        return -1;
    }
    if (mqtt_discovery_init(&g_mqtt_discovery, g_device_manager, NULL) != MQTT_DISCOVERY_OK) {
        fprintf(stderr, "Failed to initialize MQTT discovery\n");
        device_manager_destroy(g_device_manager);
        g_device_manager = NULL;
        return -1;
    }

    pthread_t mqtt_tid;
    int mqtt_ret = pthread_create(&mqtt_tid, NULL, mqtt_service, NULL);

    pthread_t log_tid;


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
        .log_filename = "gateway.log",
        .max_file_size = 5 * 1024 * 1024, // 5MB
        .max_backup_count = 3,
        .syslog_server = "127.0.0.1",
        .syslog_port = 514,
        .writer_thread_priority = 0,
        .batch_size = 50
    };

    // // 初始化日志系统
    if (log_system_init(&config, log_tid) != 0) {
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
    LOG_INFO("进入主循环 - 等待退出信号...");
    while(!g_exit_flag){  

        sleep(1);  // 减少CPU使用率
    }
    LOG_INFO("收到退出信号，主循环结束");
    if (mqtt_ret == 0) {
        pthread_join(mqtt_tid, NULL);
    }
    if (g_device_manager != NULL) {
        device_manager_destroy(g_device_manager);
        g_device_manager = NULL;
    }
    log_system_cleanup();
    sleep(2);
    LOG_INFO("主线程退出");
}

static void *mqtt_service(void *arg) {
     // 平台初始化
    if (mqtt_platform_init() != 0) {
        LOG_ERROR("MQTT平台初始化失败");
        return NULL;
    }

    // 创建MQTT客户端
    mqtt_client_t *client = mqtt_client_create();
    if (client == NULL) {
        LOG_ERROR("MQTT客户端创建失败");
        mqtt_platform_deinit();
        return NULL;
    }
    
    client->interface->set_message_callback(client->instance, mqtt_message_received_handler, &g_mqtt_discovery);
    client->interface->set_state_callback(client->instance, mqtt_state_change_handler, NULL);
    if (client->interface->connect(client->instance) != 0) {
        LOG_ERROR("MQTT连接失败");
        mqtt_client_destroy(client);
        mqtt_platform_deinit();
        return NULL;
    }
    sleep(2); // 等待连接稳定
    // 订阅业务主题
    if (client->interface->subscribe(client->instance, "tspi0", 1) != 0) {
        LOG_ERROR("订阅主题失败");
    }
    // 订阅 Home Assistant MQTT Discovery 主题（默认 homeassistant/+/+/config）
    if (mqtt_discovery_subscribe(&g_mqtt_discovery, client) != MQTT_DISCOVERY_OK) {
        LOG_WARN("订阅MQTT设备发现主题失败");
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
            LOG_WARN("消息发布失败");
        }

        // 生成消息
        snprintf(payload, sizeof(payload), "{\"led1\", %d}" , message_led1.inform_bool);
        message_led1.payload_len = strlen(payload);

        // 发布消息
        if (client->interface->publish(client->instance, &message_led1) != 0) {
            LOG_WARN("消息发布失败");
        }




        sleep(2); // 5秒发送一次消息
    }    

    // 退出循环后，在主线程中安全地清理资源
    LOG_INFO("正在清理资源...");
    if (client != NULL) {
        // 可以先尝试优雅断开连接
        client->interface->disconnect(client->instance);
        // 销毁客户端
        mqtt_client_destroy(client);
        client = NULL;
    }
    // 平台反初始化
    mqtt_platform_deinit();
    LOG_INFO("资源清理完成，程序退出");
    return NULL;
}



static void signal_handler(int sig) {
    LOG_DEBUG("收到信号 %d", sig);
    // 在信号处理函数中只设置标志位，不进行复杂操作
    g_exit_flag = 1;
}