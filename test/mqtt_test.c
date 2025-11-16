#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "protocol/mqtt_platform.h"

// 测试状态和结果
#define TEST_PASS 0
#define TEST_FAIL -1

// 测试用全局变量
static int g_message_received = 0;
static char g_last_received_topic[100] = {0};
static char g_last_received_payload[200] = {0};
static size_t g_last_received_payload_len = 0;
static mqtt_state_t g_last_state = MQTT_STATE_DISCONNECTED;

// 消息回调函数
static void test_message_callback(const char* topic, const void* payload, size_t payload_len, void* context) {
    printf("[测试] 收到消息: 主题=%s\n", topic);
    printf("[测试] 消息内容: %.*s\n", (int)payload_len, (const char*)payload);
    
    g_message_received++;
    strncpy(g_last_received_topic, topic, sizeof(g_last_received_topic) - 1);
    
    size_t copy_len = payload_len < sizeof(g_last_received_payload) - 1 ? payload_len : sizeof(g_last_received_payload) - 1;
    memcpy(g_last_received_payload, payload, copy_len);
    g_last_received_payload[copy_len] = '\0';
    g_last_received_payload_len = payload_len;
}

// 状态回调函数
static void test_state_callback(mqtt_state_t state, void* context) {
    const char* state_str = NULL;
    
    switch (state) {
        case MQTT_STATE_DISCONNECTED: state_str = "DISCONNECTED";
            break;
        case MQTT_STATE_CONNECTING: state_str = "CONNECTING";
            break;
        case MQTT_STATE_CONNECTED: state_str = "CONNECTED";
            break;
        case MQTT_STATE_DISCONNECTING: state_str = "DISCONNECTING";
            break;
        case MQTT_STATE_ERROR: state_str = "ERROR";
            break;
        default: state_str = "UNKNOWN";
            break;
    }
    
    printf("[测试] 状态变更: %s\n", state_str);
    g_last_state = state;
}

// 重置测试变量
static void reset_test_variables(void) {
    g_message_received = 0;
    memset(g_last_received_topic, 0, sizeof(g_last_received_topic));
    memset(g_last_received_payload, 0, sizeof(g_last_received_payload));
    g_last_received_payload_len = 0;
    g_last_state = MQTT_STATE_DISCONNECTED;
}

// 等待状态变更
static bool wait_for_state(mqtt_client_t* client, mqtt_state_t expected_state, int timeout_ms) {
    int iterations = timeout_ms / 100;
    int i;
    
    for (i = 0; i < iterations; i++) {
        if (client->interface->get_state(client->instance) == expected_state) {
            return true;
        }
        
        #if defined(_WIN32)
            Sleep(100);
        #else
            usleep(100000); // 100ms
        #endif
    }
    
    printf("[测试] 等待状态 %d 超时\n", expected_state);
    return false;
}

// 测试MQTT连接功能
static int test_mqtt_connection(mqtt_client_t* client) {
    int result = TEST_PASS;
    
    printf("\n=== 测试MQTT连接功能 ===\n");
    reset_test_variables();
    
    // 设置回调
    client->interface->set_message_callback(client->instance, test_message_callback, NULL);
    client->interface->set_state_callback(client->instance, test_state_callback, NULL);
    
    // 连接
    if (client->interface->connect(client->instance) != 0) {
        printf("[测试] 连接失败\n");
        return TEST_FAIL;
    }
    
    // 等待连接成功
    if (!wait_for_state(client, MQTT_STATE_CONNECTED, 2000)) {
        result = TEST_FAIL;
    }
    
    // 断开连接
    if (client->interface->disconnect(client->instance) != 0) {
        printf("[测试] 断开连接失败\n");
        return TEST_FAIL;
    }
    
    // 等待断开连接
    if (!wait_for_state(client, MQTT_STATE_DISCONNECTED, 1000)) {
        result = TEST_FAIL;
    }
    
    if (result == TEST_PASS) {
        printf("[测试] MQTT连接功能测试通过\n");
    } else {
        printf("[测试] MQTT连接功能测试失败\n");
    }
    
    return result;
}

// 测试MQTT发布功能
static int test_mqtt_publish(mqtt_client_t* client) {
    int result = TEST_PASS;
    mqtt_message_t message;
    const char* test_topic = "test/topic";
    const char* test_payload = "这是测试消息";
    
    printf("\n=== 测试MQTT发布功能 ===\n");
    reset_test_variables();
    
    // 连接
    if (client->interface->connect(client->instance) != 0) {
        printf("[测试] 连接失败\n");
        return TEST_FAIL;
    }
    
    if (!wait_for_state(client, MQTT_STATE_CONNECTED, 2000)) {
        return TEST_FAIL;
    }
    
    // 准备消息
    message.topic = test_topic;
    message.payload = test_payload;
    message.payload_len = strlen(test_payload);
    message.qos = 1;
    message.retained = false;
    
    // 发布消息
    if (client->interface->publish(client->instance, &message) != 0) {
        printf("[测试] 发布消息失败\n");
        result = TEST_FAIL;
    } else {
        printf("[测试] 发布消息成功\n");
    }
    
    // 断开连接
    client->interface->disconnect(client->instance);
    
    if (result == TEST_PASS) {
        printf("[测试] MQTT发布功能测试通过\n");
    } else {
        printf("[测试] MQTT发布功能测试失败\n");
    }
    
    return result;
}

// 测试MQTT订阅和消息接收功能
static int test_mqtt_subscribe_and_receive(mqtt_client_t* client) {
    int result = TEST_PASS;
    mqtt_message_t message;
    const char* test_topic = "test/subscribe";
    const char* test_payload = "订阅测试消息";
    
    printf("\n=== 测试MQTT订阅和消息接收功能 ===\n");
    reset_test_variables();
    
    // 连接
    if (client->interface->connect(client->instance) != 0) {
        printf("[测试] 连接失败\n");
        return TEST_FAIL;
    }
    
    if (!wait_for_state(client, MQTT_STATE_CONNECTED, 2000)) {
        return TEST_FAIL;
    }
    
    // 订阅主题
    if (client->interface->subscribe(client->instance, test_topic, 1) != 0) {
        printf("[测试] 订阅主题失败\n");
        result = TEST_FAIL;
    } else {
        printf("[测试] 订阅主题成功\n");
    }
    
    // 等待订阅生效
    #if defined(_WIN32)
        Sleep(200);
    #else
        usleep(200000); // 200ms
    #endif
    
    // 发布消息到已订阅的主题
    message.topic = test_topic;
    message.payload = test_payload;
    message.payload_len = strlen(test_payload);
    message.qos = 1;
    message.retained = false;
    
    if (client->interface->publish(client->instance, &message) != 0) {
        printf("[测试] 发布消息失败\n");
        result = TEST_FAIL;
    }
    
    // 等待消息接收
    #if defined(_WIN32)
        Sleep(500);
    #else
        usleep(500000); // 500ms
    #endif
    
    // 验证消息是否正确接收
    if (g_message_received != 1) {
        printf("[测试] 期望收到1条消息，但收到了%d条\n", g_message_received);
        result = TEST_FAIL;
    } else if (strcmp(g_last_received_topic, test_topic) != 0) {
        printf("[测试] 收到的主题不匹配: 期望=%s, 实际=%s\n", test_topic, g_last_received_topic);
        result = TEST_FAIL;
    } else if (strcmp(g_last_received_payload, test_payload) != 0) {
        printf("[测试] 收到的消息内容不匹配: 期望=%s, 实际=%s\n", test_payload, g_last_received_payload);
        result = TEST_FAIL;
    } else {
        printf("[测试] 成功接收订阅消息\n");
    }
    
    // 取消订阅
    if (client->interface->unsubscribe(client->instance, test_topic) != 0) {
        printf("[测试] 取消订阅失败\n");
        result = TEST_FAIL;
    } else {
        printf("[测试] 取消订阅成功\n");
    }
    
    // 断开连接
    client->interface->disconnect(client->instance);
    
    if (result == TEST_PASS) {
        printf("[测试] MQTT订阅和消息接收功能测试通过\n");
    } else {
        printf("[测试] MQTT订阅和消息接收功能测试失败\n");
    }
    
    return result;
}

// 运行所有测试
static int run_all_tests(mqtt_client_t* client) {
    int test_count = 0;
    int pass_count = 0;
    int result;
    
    printf("开始运行MQTT平台层测试...\n");
    printf("使用 %s\n\n", (client->instance == NULL || client->interface == NULL) ? "未知实现" : "MQTT平台实现");
    
    // 运行测试用例
    test_count++;
    result = test_mqtt_connection(client);
    if (result == TEST_PASS) pass_count++;
    
    test_count++;
    result = test_mqtt_publish(client);
    if (result == TEST_PASS) pass_count++;
    
    test_count++;
    result = test_mqtt_subscribe_and_receive(client);
    if (result == TEST_PASS) pass_count++;
    
    // 打印测试结果汇总
    printf("\n=== 测试结果汇总 ===\n");
    printf("总测试数: %d\n", test_count);
    printf("通过数: %d\n", pass_count);
    printf("失败数: %d\n", test_count - pass_count);
    
    if (pass_count == test_count) {
        printf("🎉 所有测试通过!\n");
        return TEST_PASS;
    } else {
        printf("❌ 有测试失败\n");
        return TEST_FAIL;
    }
}

int main(int argc, char* argv[]) {
    mqtt_client_t* client = NULL;
    mqtt_config_t config = {
        .broker_address = "test-broker:1883",
        .client_id = "mqtt-test-client",
        .username = NULL,
        .password = NULL,
        .keepalive_interval = 60,
        .qos_level = 1,
        .clean_session = true
    };
    
    int use_mock = 0;
    
    // 解析命令行参数
    if (argc > 1) {
        if (strcmp(argv[1], "--mock") == 0 || strcmp(argv[1], "-m") == 0) {
            use_mock = 1;
        }
    }
    
    // 初始化MQTT平台
    printf("初始化MQTT平台层...\n");
    if (mqtt_platform_init() != 0) {
        printf("MQTT平台层初始化失败\n");
        return -1;
    }
    
    // 根据参数选择创建真实客户端还是模拟客户端
    if (use_mock) {
        printf("创建模拟MQTT客户端...\n");
        client = mqtt_client_create_mock(&config);
    } else {
        printf("创建真实MQTT客户端...\n");
        client = mqtt_client_create_with_config(&config);
    }
    
    if (!client) {
        printf("创建MQTT客户端失败\n");
        mqtt_platform_deinit();
        return -1;
    }
    
    // 运行测试
    int test_result = run_all_tests(client);
    
    // 清理资源
    printf("\n清理测试资源...\n");
    mqtt_client_destroy(client);
    mqtt_platform_deinit();
    
    return test_result;
}