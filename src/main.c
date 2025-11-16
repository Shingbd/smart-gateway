#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "protocol/mqtt_platform.h"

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
    
    // 平台初始化
    if (mqtt_platform_init() != 0) {
        printf("MQTT平台初始化失败\n");
        return -1;
    }
    
    // 创建MQTT客户端
    mqtt_client_t *client = mqtt_client_create();
    if (client == NULL) {
        printf("MQTT客户端创建失败\n");
        mqtt_platform_deinit();
        return -1;
    }
    client->interface->set_message_callback(client->instance, mqtt_message_received_handler, NULL);
    client->interface->set_state_callback(client->instance, mqtt_state_change_handler, NULL);
    if (client->interface->connect(client->instance) != 0) {
        printf("MQTT连接失败\n");
        mqtt_client_destroy(client);
        mqtt_platform_deinit();
        return -1;
    }
    sleep(2); // 等待连接稳定
    // 订阅主题
    if (client->interface->subscribe(client->instance, "tspi0", 1) != 0) {
        printf("订阅主题失败\n");
    }
    
    // 主循环
    int message_count = 0;
    char payload[100];
    
    while(1) {
        // 准备消息
        mqtt_message_t message = {
            .topic = "tspi0",
            .payload = payload,
            .qos = 1,
            .retained = false
        };
        
        // 生成测试消息
        snprintf(payload, sizeof(payload), "测试消息内容 - 消息编号: %d", message_count++);
        message.payload_len = strlen(payload);
        
        // 发布消息
        if (client->interface->publish(client->instance, &message) != 0) {
            printf("消息发布失败\n");
        }
        
        sleep(5); // 5秒发送一次消息
    }    
    
    // 清理资源（理论上不会执行到这里）
    client->interface->unsubscribe(client->instance, "tspi0");
    client->interface->disconnect(client->instance);
    mqtt_client_destroy(client);
    mqtt_platform_deinit();
    return 0;
}
