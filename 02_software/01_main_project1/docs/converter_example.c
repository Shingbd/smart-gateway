#include "../3_protocol/converter/protocol_types.h"
#include "../3_protocol/converter/unified_converter.h"
#include "../3_protocol/converter/mqtt_adapter.h"
#include "../3_protocol/converter/modbus_adapter.h"
#include "../3_protocol/converter/message_router.h"
#include "../1_core/device/device_manage.h"
#include "../2_untils/log/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>

// 全局变量
static volatile bool running = true;

// 信号处理函数
void signal_handler(int sig) {
    printf("\n[MAIN] 收到信号 %d，准备退出...\n", sig);
    running = false;
}

// 数据变化回调函数
void data_change_callback(const unified_device_data_t* data,
                         protocol_type_t src_protocol,
                         void* user_data) {
    printf("[CALLBACK] 数据变化: 设备ID=%u, 协议=%s, 类型=%s\n",
           data->device_id,
           protocol_type_to_string(src_protocol),
           (data->device_type == DEVICE_TYPE_SWITCH) ? "开关" :
           (data->device_type == DEVICE_TYPE_NUMBER) ? "数值" :
           (data->device_type == DEVICE_TYPE_SENSOR) ? "传感器" : "其他");

    // 打印具体数据
    switch (data->device_type) {
        case DEVICE_TYPE_SWITCH:
            printf("[CALLBACK]   开关状态: %s\n", data->data.switch_data.state ? "开启" : "关闭");
            break;
        case DEVICE_TYPE_NUMBER:
            printf("[CALLBACK]   数值: %.2f %s\n", data->data.number_data.value, data->data.number_data.unit);
            break;
        case DEVICE_TYPE_SENSOR:
            printf("[CALLBACK]   温度: %.1f°C, 湿度: %.1f%%\n",
                   data->data.sensor_data.temperature,
                   data->data.sensor_data.humidity);
            break;
        default:
            break;
    }
}

// 模拟MQTT消息接收
void* simulate_mqtt_thread(void* arg) {
    mqtt_adapter_context_t* mqtt_ctx = (mqtt_adapter_context_t*)arg;
    uint32_t counter = 0;

    printf("[SIMULATE] MQTT模拟线程启动\n");

    while (running) {
        counter++;

        // 模拟温度传感器数据
        if (counter % 5 == 1) { // 每5秒一次
            unified_device_data_t temp_data;
            memset(&temp_data, 0, sizeof(temp_data));
            temp_data.device_id = 101; // 温度传感器
            temp_data.device_type = DEVICE_TYPE_NUMBER;
            temp_data.src_protocol = PROTOCOL_MQTT;
            temp_data.direction = DATA_DIR_INGRESS;
            temp_data.timestamp = time(NULL);
            temp_data.quality = DATA_QUALITY_GOOD;
            temp_data.data.number_data.value = 20.0f + (rand() % 100) / 10.0f; // 20-30度
            strcpy(temp_data.data.number_data.unit, "°C");

            // 发送到转换器
            protocol_raw_data_t raw_data;
            raw_data.protocol = PROTOCOL_MQTT;
            raw_data.raw_data = &temp_data;
            raw_data.data_size = sizeof(temp_data);
            raw_data.timestamp = temp_data.timestamp;
            strcpy(raw_data.device_address, "home/device/101/status");

            converter_protocol_to_unified(mqtt_ctx->converter, &raw_data, &temp_data);
        }

        // 模拟开关控制
        if (counter % 8 == 3) { // 每8秒一次
            unified_device_data_t switch_data;
            memset(&switch_data, 0, sizeof(switch_data));
            switch_data.device_id = 201; // 灯光开关
            switch_data.device_type = DEVICE_TYPE_SWITCH;
            switch_data.src_protocol = PROTOCOL_MQTT;
            switch_data.direction = DATA_DIR_EGRESS;
            switch_data.timestamp = time(NULL);
            switch_data.quality = DATA_QUALITY_GOOD;
            switch_data.writable = true;
            switch_data.data.switch_data.state = (counter % 16 == 3); // 每16秒切换一次

            protocol_raw_data_t raw_data;
            raw_data.protocol = PROTOCOL_MQTT;
            raw_data.raw_data = &switch_data;
            raw_data.data_size = sizeof(switch_data);
            raw_data.timestamp = switch_data.timestamp;
            strcpy(raw_data.device_address, "home/device/201/set");

            converter_protocol_to_unified(mqtt_ctx->converter, &raw_data, &switch_data);
        }

        sleep(1);
    }

    printf("[SIMULATE] MQTT模拟线程退出\n");
    return NULL;
}

// 模拟Modbus数据读取
void* simulate_modbus_thread(void* arg) {
    modbus_adapter_context_t* modbus_ctx = (modbus_adapter_context_t*)arg;
    uint32_t counter = 0;

    printf("[SIMULATE] Modbus模拟线程启动\n");

    while (running) {
        counter++;

        // 模拟读取Modbus设备
        if (counter % 3 == 1) { // 每3秒一次
            // 模拟湿度传感器（设备ID 102）
            unified_device_data_t humidity_data;
            memset(&humidity_data, 0, sizeof(humidity_data));
            humidity_data.device_id = 102;
            humidity_data.device_type = DEVICE_TYPE_NUMBER;
            humidity_data.src_protocol = PROTOCOL_MODBUS;
            humidity_data.direction = DATA_DIR_INGRESS;
            humidity_data.timestamp = time(NULL);
            humidity_data.quality = DATA_QUALITY_GOOD;
            humidity_data.data.number_data.value = 40.0f + (rand() % 200) / 10.0f; // 40-60%
            strcpy(humidity_data.data.number_data.unit, "%");

            protocol_raw_data_t raw_data;
            raw_data.protocol = PROTOCOL_MODBUS;
            raw_data.raw_data = &humidity_data;
            raw_data.data_size = sizeof(humidity_data);
            raw_data.timestamp = humidity_data.timestamp;
            strcpy(raw_data.device_address, "1:holding:40002");

            converter_protocol_to_unified(modbus_ctx->converter, &raw_data, &humidity_data);
        }

        sleep(1);
    }

    printf("[SIMULATE] Modbus模拟线程退出\n");
    return NULL;
}

int main() {
    printf("=== 协议转换系统演示程序 ===\n");

    // 设置信号处理
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // 初始化日志系统
    // platform_linux_init();
    // log_register_platform(get_linux_platform_interface());

    // 1. 创建设备管理器
    device_manager_t* device_manager = malloc(sizeof(device_manager_t));
    if (device_manager_init(device_manager, 100) != 0) {
        printf("[MAIN] 设备管理器初始化失败\n");
        return -1;
    }
    printf("[MAIN] 设备管理器初始化成功\n");

    // 2. 创建协议转换器
    protocol_converter_t* converter;
    if (protocol_converter_create(&converter, device_manager) != CONVERT_SUCCESS) {
        printf("[MAIN] 协议转换器创建失败\n");
        return -1;
    }
    printf("[MAIN] 协议转换器创建成功\n");

    // 设置数据变化回调
    converter_set_change_callback(converter, data_change_callback, NULL);

    // 3. 创建MQTT适配器（模拟）
    mqtt_adapter_context_t mqtt_ctx;
    if (mqtt_adapter_init(&mqtt_ctx, converter, NULL) != CONVERT_SUCCESS) {
        printf("[MAIN] MQTT适配器初始化失败\n");
        return -1;
    }
    printf("[MAIN] MQTT适配器初始化成功\n");

    // 添加MQTT设备
    mqtt_adapter_add_device(&mqtt_ctx, 101, "temperature_sensor", DEVICE_TYPE_NUMBER, true, true, 30);
    mqtt_adapter_add_device(&mqtt_ctx, 201, "light_switch", DEVICE_TYPE_SWITCH, true, true, 0);

    // 4. 创建Modbus适配器（模拟）
    modbus_adapter_context_t modbus_ctx;
    if (modbus_adapter_init(&modbus_ctx, converter, "/dev/ttyUSB0", 9600, 'N', 8, 1) != CONVERT_SUCCESS) {
        printf("[MAIN] Modbus适配器初始化失败\n");
        return -1;
    }
    printf("[MAIN] Modbus适配器初始化成功\n");

    // 添加Modbus设备
    modbus_adapter_add_device(&modbus_ctx, 102, 1, MODBUS_INPUT_REGISTER, 40002, 1, DEVICE_TYPE_NUMBER, 0.1f, 0.0f, 5);
    modbus_adapter_add_device(&modbus_ctx, 202, 2, MODBUS_COIL, 1, 1, DEVICE_TYPE_SWITCH, 1.0f, 0.0f, 0);

    // 5. 创建消息路由器
    message_router_t* router;
    if (message_router_create(&router, converter) != CONVERT_SUCCESS) {
        printf("[MAIN] 消息路由器创建失败\n");
        return -1;
    }
    printf("[MAIN] 消息路由器创建成功\n");

    // 启动路由器
    router_start(router);

    // 6. 添加路由规则
    // MQTT温度传感器 -> Modbus
    message_route_rule_t rule1;
    router_create_mqtt_to_modbus_rule(&rule1, 1, 101, 102);
    rule1.scale_factor = 10.0f; // 温度放大10倍存入Modbus
    router_add_rule(router, &rule1);

    // MQTT开关 -> Modbus
    message_route_rule_t rule2;
    router_create_mqtt_to_modbus_rule(&rule2, 2, 201, 202);
    router_add_rule(router, &rule2);

    // Modbus湿度传感器 -> MQTT
    message_route_rule_t rule3;
    memset(&rule3, 0, sizeof(rule3));
    rule3.rule_id = 3;
    snprintf(rule3.name, sizeof(rule3.name), "Modbus湿度到MQTT");
    rule3.type = ROUTE_TYPE_BROADCAST;
    rule3.priority = ROUTE_PRIORITY_NORMAL;
    rule3.src_protocol = PROTOCOL_MODBUS;
    rule3.src_device_id = 102;
    rule3.dst_protocols[0] = PROTOCOL_MQTT;
    rule3.dst_protocol_count = 1;
    rule3.scale_factor = 0.1f; // Modbus值缩小10倍作为湿度
    rule3.enabled = true;
    router_add_rule(router, &rule3);

    // 7. 添加设备映射
    converter_add_device_mapping(converter, 101, PROTOCOL_MQTT, "home/device/101/status", true);
    converter_add_device_mapping(converter, 102, PROTOCOL_MODBUS, "1:holding:40002", true);
    converter_add_device_mapping(converter, 201, PROTOCOL_MQTT, "home/device/201/set", true);
    converter_add_device_mapping(converter, 202, PROTOCOL_MODBUS, "2:coil:1", true);

    // 8. 启动模拟线程
    pthread_t mqtt_sim_thread, modbus_sim_thread;
    pthread_create(&mqtt_sim_thread, NULL, simulate_mqtt_thread, &mqtt_ctx);
    pthread_create(&modbus_sim_thread, NULL, simulate_modbus_thread, &modbus_ctx);

    printf("[MAIN] 系统初始化完成，开始运行...\n");
    printf("[MAIN] 按Ctrl+C退出\n\n");

    // 主循环
    while (running) {
        // 显示统计信息
        sleep(10);

        converter_stats_t stats;
        converter_get_stats(converter, &stats);

        uint32_t total_msgs, routed_msgs, dropped_msgs;
        size_t queue_size;
        router_get_statistics(router, &total_msgs, &routed_msgs, &dropped_msgs, &queue_size);

        printf("\n[STATS] 协议转换器: 总转换=%u, 成功=%u, 失败=%u\n",
               stats.total_conversions, stats.successful_conversions, stats.failed_conversions);
        printf("[STATS] 消息路由器: 总消息=%u, 路由=%u, 丢弃=%u, 队列大小=%zu\n",
               total_msgs, routed_msgs, dropped_msgs, queue_size);
    }

    // 清理
    printf("\n[MAIN] 正在清理资源...\n");

    pthread_join(mqtt_sim_thread, NULL);
    pthread_join(modbus_sim_thread, NULL);

    router_stop(router);
    router_destroy(router);

    modbus_adapter_cleanup(&modbus_ctx);
    mqtt_adapter_cleanup(&mqtt_ctx);

    protocol_converter_destroy(converter);
    device_manager_cleanup(device_manager);
    free(device_manager);

    printf("[MAIN] 清理完成，程序退出\n");
    return 0;
}