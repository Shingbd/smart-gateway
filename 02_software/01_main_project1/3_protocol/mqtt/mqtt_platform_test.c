/**
 * @file mqtt_platform_test.c
 * @brief MQTT平台层测试实现（用于构建测试）
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../2_untils/log/log.h"

// 临时的MQTT实现，用于测试构建系统
int mqtt_init(void) {
    LOG_INFO("MQTT: 初始化成功");
    return 0;
}

int mqtt_connect(const char* host, int port) {
    LOG_INFO("MQTT: 连接到 %s:%d", host, port);
    return 0;
}

int mqtt_publish(const char* topic, const char* message) {
    LOG_INFO("MQTT: 发布消息到 %s: %s", topic, message);
    return 0;
}

void mqtt_cleanup(void) {
    LOG_INFO("MQTT: 清理完成");
}