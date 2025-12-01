/**
 * @file main.c
 * @brief 智能家居网关主程序
 * @version 1.0
 * @date 2024-12-01
 */

#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include "device/device_manage.h"
#include "list.h"
#include "log/log.h"
#include "platform_linux.h"
#include "mqtt/mqtt_platform.h"
#include "zigbee/zigbee.h"
#include "usart/usart.h"

// 全局设备管理器
static device_manager_t g_device_manager;

// 信号处理函数
void signal_handler(int sig) {
    printf("\n收到信号 %d, 正在退出程序...\n", sig);
    device_manager_destroy(&g_device_manager);
    exit(0);
}

int main() {
    int ret = 0;

    printf("智能家居网关启动中...\n");

    // 注册信号处理
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // 初始化日志系统
    if (log_init() != 0) {
        fprintf(stderr, "日志系统初始化失败\n");
        return -1;
    }

    // 初始化设备管理器
    if (device_manager_init(&g_device_manager, 100) != DEVICE_OK) {
        log_error("设备管理器初始化失败");
        ret = -1;
        goto cleanup;
    }

    log_info("智能家居网关启动成功");

    // TODO: 添加具体的业务逻辑
    // - 初始化MQTT连接
    // - 初始化Zigbee协议栈
    // - 初始化串口通信
    // - 启动设备发现和管理
    // - 启动主循环

    printf("智能家居网关运行中，按 Ctrl+C 退出...\n");

    // 主循环
    while (1) {
        // 检查设备状态
        device_manager_check_all(&g_device_manager);

        // 处理设备事件
        // TODO: 添加具体的事件处理逻辑

        sleep(1);  // 1秒轮询间隔
    }

cleanup:
    log_info("智能家居网关正在关闭");
    device_manager_destroy(&g_device_manager);
    log_cleanup();

    return ret;
}