/**
 * @file mqtt_discovery_test.c
 * @brief Home Assistant MQTT Discovery 本地独立单测（不依赖真实 MQTT broker）
 *
 * 编译运行示例（在 02_software/01_main_project1 目录下）：
 *   gcc -std=c11 -Wall -Wextra -pthread \
 *       -I1_core/device -I2_untils/list -I2_untils/log -I3_protocol/mqtt \
 *       -I5_lib/cjson-aarch64/include \
 *       3_protocol/mqtt/mqtt_discovery_test.c \
 *       3_protocol/mqtt/mqtt_discovery.c \
 *       1_core/device/device_manage.c \
 *       2_untils/list/list.c \
 *       /usr/lib/x86_64-linux-gnu/libcjson.so.1 \
 *       -o /tmp/mqtt_discovery_test && /tmp/mqtt_discovery_test
 */

#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "device_manage.h"
#include "log.h"
#include "mqtt_discovery.h"

// 单测不启动异步日志后台线程，提供空全局日志上下文，LOG_* 宏安全跳过
log_context_t *g_log_ctx = NULL;
void log_write(const log_entry_t *entry) { (void)entry; }

// ================= Mock MQTT Client（验证订阅接线） =================

typedef struct {
    int subscribe_calls;
    char last_topic[128];
    int last_qos;
} mock_mqtt_instance_t;

static int mock_subscribe(void *instance, const char *topic, int qos) {
    mock_mqtt_instance_t *m = (mock_mqtt_instance_t *)instance;
    m->subscribe_calls++;
    strncpy(m->last_topic, topic, sizeof(m->last_topic) - 1);
    m->last_topic[sizeof(m->last_topic) - 1] = '\0';
    m->last_qos = qos;
    return 0;
}

static const mqtt_client_interface_t g_mock_mqtt_if = {
    .subscribe = mock_subscribe
};

// ================= 测试用例 =================

static void test_subscribe_wiring(void) {
    device_manager_t *mgr = (device_manager_t *)malloc(sizeof(device_manager_t));
    assert(mgr != NULL);
    assert(device_manager_init(mgr) == DEVICE_OK);

    mqtt_discovery_t disc;
    assert(mqtt_discovery_init(&disc, mgr, NULL) == MQTT_DISCOVERY_OK);
    assert(strcmp(disc.subscribe_topic, "homeassistant/+/+/config") == 0);

    mock_mqtt_instance_t mock_inst = {0};
    mqtt_client_t mock_client = {
        .instance = &mock_inst,
        .interface = &g_mock_mqtt_if
    };

    assert(mqtt_discovery_subscribe(&disc, &mock_client) == MQTT_DISCOVERY_OK);
    assert(mock_inst.subscribe_calls == 1);
    assert(strcmp(mock_inst.last_topic, "homeassistant/+/+/config") == 0);
    assert(mock_inst.last_qos == 1);

    // 关闭开关时不订阅
    mqtt_discovery_config_t disabled_cfg = mqtt_discovery_default_config();
    disabled_cfg.enabled = false;
    assert(mqtt_discovery_init(&disc, mgr, &disabled_cfg) == MQTT_DISCOVERY_OK);
    assert(mqtt_discovery_subscribe(&disc, &mock_client) == MQTT_DISCOVERY_IGNORED);
    assert(mock_inst.subscribe_calls == 1);

    device_manager_destroy(mgr);
    printf("[PASS] test_subscribe_wiring\n");
}

static void test_light_and_sensor_discovery_and_dedup(void) {
    device_manager_t *mgr = (device_manager_t *)malloc(sizeof(device_manager_t));
    assert(mgr != NULL);
    assert(device_manager_init(mgr) == DEVICE_OK);

    mqtt_discovery_t disc;
    assert(mqtt_discovery_init(&disc, mgr, NULL) == MQTT_DISCOVERY_OK);

    // 1) 灯具发现样例（标准 4 段主题）
    const char *light_topic = "homeassistant/light/lamp_living_01/config";
    const char *light_payload =
        "{"
        "  \"unique_id\": \"lamp_living_01\","
        "  \"name\": \"Living Room Light\","
        "  \"state_topic\": \"zigbee2mqtt/lamp_living_01/state\","
        "  \"command_topic\": \"zigbee2mqtt/lamp_living_01/set\","
        "  \"device\": {"
        "    \"name\": \"Ceiling Lamp\","
        "    \"model\": \"LED-RGB-01\","
        "    \"manufacturer\": \"Acme\""
        "  }"
        "}";

    uint32_t light_id = 0;
    bool created = false;
    assert(mqtt_discovery_handle_message(&disc, light_topic, light_payload,
                                         strlen(light_payload), &light_id, &created) == MQTT_DISCOVERY_OK);
    assert(created == true);
    assert(light_id > 0);
    assert(disc.discovered_new_count == 1);
    assert(disc.discovered_upd_count == 0);

    // 按 ID 与 unique_id 均可查到
    device_info_t *found_ptr = NULL;
    assert(device_manager_find(mgr, light_id, &found_ptr) == DEVICE_OK);
    assert(found_ptr->type == DEVICE_TYPE_SWITCH);
    assert(found_ptr->state == DEVICE_STATE_ONLINE);
    assert(strcmp(found_ptr->name, "Living Room Light") == 0);
    assert(strcmp(found_ptr->label, "LED-RGB-01") == 0);
    assert(strcmp(found_ptr->unique_id, "lamp_living_01") == 0);
    assert(strcmp(found_ptr->state_topic, "zigbee2mqtt/lamp_living_01/state") == 0);
    assert(strcmp(found_ptr->command_topic, "zigbee2mqtt/lamp_living_01/set") == 0);

    // 2) 传感器发现样例（5 段含 node_id + HA 缩写字段）
    const char *sensor_topic = "homeassistant/sensor/esp32_node1/bedroom_temp/config";
    const char *sensor_payload =
        "{"
        "  \"uniq_id\": \"sensor_bedroom_temp_01\","
        "  \"name\": \"Bedroom Temp\","
        "  \"stat_t\": \"home/bedroom/temp\","
        "  \"unit_of_meas\": \"C\","
        "  \"device\": {"
        "    \"mdl\": \"DHT22\""
        "  }"
        "}";

    uint32_t sensor_id = 0;
    assert(mqtt_discovery_handle_message(&disc, sensor_topic, sensor_payload,
                                         strlen(sensor_payload), &sensor_id, &created) == MQTT_DISCOVERY_OK);
    assert(created == true);
    assert(sensor_id != light_id);

    device_info_t sensor_snap;
    assert(device_manager_find_by_unique_id(mgr, "sensor_bedroom_temp_01", &sensor_snap) == DEVICE_OK);
    assert(sensor_snap.id == sensor_id);
    assert(sensor_snap.type == DEVICE_TYPE_SENSOR);
    assert(sensor_snap.state == DEVICE_STATE_ONLINE);
    assert(strcmp(sensor_snap.name, "Bedroom Temp") == 0);
    assert(strcmp(sensor_snap.label, "DHT22") == 0);
    assert(strcmp(sensor_snap.params.number_data.unit, "C") == 0);

    uint32_t count = 0;
    assert(device_manager_count(mgr, &count) == DEVICE_OK);
    assert(count == 2);

    // 3) 同 unique_id 二次 discovery：去重更新，不双份建节点
    const char *light_payload_v2 =
        "{"
        "  \"unique_id\": \"lamp_living_01\","
        "  \"name\": \"Living Light v2\","
        "  \"command_topic\": \"zigbee2mqtt/lamp_living_01/set_v2\","
        "  \"device\": { \"model\": \"LED-RGB-02\" }"
        "}";
    uint32_t light_id_v2 = 0;
    assert(mqtt_discovery_handle_message(&disc, light_topic, light_payload_v2,
                                         strlen(light_payload_v2), &light_id_v2, &created) == MQTT_DISCOVERY_OK);
    assert(created == false);
    assert(light_id_v2 == light_id);
    assert(disc.discovered_new_count == 2);
    assert(disc.discovered_upd_count == 1);

    assert(device_manager_count(mgr, &count) == DEVICE_OK);
    assert(count == 2); // 绝不双份

    device_info_t light_snap;
    assert(device_manager_find_by_unique_id(mgr, "lamp_living_01", &light_snap) == DEVICE_OK);
    assert(light_snap.id == light_id);
    assert(strcmp(light_snap.name, "Living Light v2") == 0);
    assert(strcmp(light_snap.label, "LED-RGB-02") == 0);
    assert(strcmp(light_snap.command_topic, "zigbee2mqtt/lamp_living_01/set_v2") == 0);
    // 未在 v2 中重复下发的 state_topic 保持原值
    assert(strcmp(light_snap.state_topic, "zigbee2mqtt/lamp_living_01/state") == 0);

    // 4) HA 空 retained payload 清除 -> 显式离线，随后重发 config 恢复在线且不双份
    assert(mqtt_discovery_handle_message(&disc, light_topic, "", 0, NULL, NULL) == MQTT_DISCOVERY_REMOVED);
    device_state_t st = DEVICE_STATE_ONLINE;
    assert(device_manager_get_state(mgr, light_id, &st) == DEVICE_OK);
    assert(st == DEVICE_STATE_OFFLINE);

    assert(mqtt_discovery_handle_message(&disc, light_topic, light_payload_v2,
                                         strlen(light_payload_v2), &light_id_v2, &created) == MQTT_DISCOVERY_OK);
    assert(created == false);
    assert(light_id_v2 == light_id);
    assert(device_manager_get_state(mgr, light_id, &st) == DEVICE_OK);
    assert(st == DEVICE_STATE_ONLINE);
    assert(device_manager_count(mgr, &count) == DEVICE_OK);
    assert(count == 2);

    device_manager_destroy(mgr);
    printf("[PASS] test_light_and_sensor_discovery_and_dedup\n");
}

static void test_invalid_and_edge_cases(void) {
    device_manager_t *mgr = (device_manager_t *)malloc(sizeof(device_manager_t));
    assert(mgr != NULL);
    assert(device_manager_init(mgr) == DEVICE_OK);

    mqtt_discovery_t disc;
    assert(mqtt_discovery_init(&disc, mgr, NULL) == MQTT_DISCOVERY_OK);

    // 非发现主题：静默忽略
    assert(mqtt_discovery_handle_message(&disc, "tspi0", "{\"led\":1}", 9, NULL, NULL) == MQTT_DISCOVERY_IGNORED);
    assert(mqtt_discovery_handle_message(&disc, "homeassistant/light/lamp/state", "ON", 2, NULL, NULL) == MQTT_DISCOVERY_IGNORED);
    assert(disc.parse_error_count == 0);

    // 非法 JSON
    assert(mqtt_discovery_handle_message(&disc, "homeassistant/light/bad/config", "{not_json", 9, NULL, NULL) == MQTT_DISCOVERY_ERR_INVALID_JSON);

    // 缺少 unique_id
    const char *no_uid = "{\"name\":\"No UID Lamp\"}";
    assert(mqtt_discovery_handle_message(&disc, "homeassistant/light/nouid/config", no_uid, strlen(no_uid), NULL, NULL) == MQTT_DISCOVERY_ERR_MISSING_FIELD);

    // 不支持的 HA component
    const char *cam_json = "{\"unique_id\":\"cam_01\",\"name\":\"Front Cam\"}";
    assert(mqtt_discovery_handle_message(&disc, "homeassistant/camera/front/config", cam_json, strlen(cam_json), NULL, NULL) == MQTT_DISCOVERY_ERR_UNSUPPORTED_COMPONENT);

    // 超大 payload
    char huge[MQTT_DISCOVERY_MAX_PAYLOAD + 32];
    memset(huge, 'a', sizeof(huge));
    assert(mqtt_discovery_handle_message(&disc, "homeassistant/light/huge/config", huge, sizeof(huge), NULL, NULL) == MQTT_DISCOVERY_ERR_PAYLOAD_TOO_LARGE);

    assert(disc.parse_error_count == 4);

    // 非 NUL 结尾缓冲区：严格按 payload_len 截断解析
    const char raw_buf[] = "{\"unique_id\":\"slice_01\",\"name\":\"Slice Switch\"}TRAILING_GARBAGE";
    size_t valid_len = strchr(raw_buf, '}') - raw_buf + 1;
    uint32_t dev_id = 0;
    bool created = false;
    assert(mqtt_discovery_handle_message(&disc, "homeassistant/switch/slice_01/config",
                                         raw_buf, valid_len, &dev_id, &created) == MQTT_DISCOVERY_OK);
    assert(created == true);
    device_info_t snap;
    assert(device_manager_find_by_unique_id(mgr, "slice_01", &snap) == DEVICE_OK);
    assert(strcmp(snap.name, "Slice Switch") == 0);

    uint32_t count = 0;
    assert(device_manager_count(mgr, &count) == DEVICE_OK);
    assert(count == 1);

    device_manager_destroy(mgr);
    printf("[PASS] test_invalid_and_edge_cases\n");
}

// ================= 多线程并发发现 + 查询测试 =================

typedef struct {
    mqtt_discovery_t *disc;
    int worker_id;
} thread_arg_t;

static void *concurrent_discovery_writer(void *arg) {
    thread_arg_t *ta = (thread_arg_t *)arg;
    char topic[128];
    char payload[256];

    // 每个线程反复注册相同的 10 个设备（模拟并发重复 discovery）
    for (int round = 0; round < 20; ++round) {
        for (int i = 0; i < 10; ++i) {
            snprintf(topic, sizeof(topic), "homeassistant/sensor/dev_%d/config", i);
            snprintf(payload, sizeof(payload),
                     "{\"unique_id\":\"uid_dev_%d\",\"name\":\"Sensor %d (w%d r%d)\"}",
                     i, i, ta->worker_id, round);
            mqtt_discovery_result_t res = mqtt_discovery_handle_message(
                ta->disc, topic, payload, strlen(payload), NULL, NULL);
            assert(res == MQTT_DISCOVERY_OK);
        }
    }
    return NULL;
}

static void *concurrent_reader(void *arg) {
    device_manager_t *mgr = (device_manager_t *)arg;
    for (int i = 0; i < 200; ++i) {
        uint32_t count = 0;
        assert(device_manager_count(mgr, &count) == DEVICE_OK);
        assert(count <= 10);

        device_info_t *all = NULL;
        uint32_t all_cnt = 0;
        assert(device_manager_get_all_list(mgr, &all, &all_cnt) == DEVICE_OK);
        free(all);

        device_info_t snap;
        (void)device_manager_find_by_unique_id(mgr, "uid_dev_5", &snap);
    }
    return NULL;
}

static void test_concurrent_discovery_thread_safety(void) {
    device_manager_t *mgr = (device_manager_t *)malloc(sizeof(device_manager_t));
    assert(mgr != NULL);
    assert(device_manager_init(mgr) == DEVICE_OK);

    mqtt_discovery_t disc;
    assert(mqtt_discovery_init(&disc, mgr, NULL) == MQTT_DISCOVERY_OK);

    pthread_t writers[4];
    pthread_t readers[2];
    thread_arg_t args[4];

    for (int i = 0; i < 4; ++i) {
        args[i].disc = &disc;
        args[i].worker_id = i;
        assert(pthread_create(&writers[i], NULL, concurrent_discovery_writer, &args[i]) == 0);
    }
    for (int i = 0; i < 2; ++i) {
        assert(pthread_create(&readers[i], NULL, concurrent_reader, mgr) == 0);
    }

    for (int i = 0; i < 4; ++i) {
        pthread_join(writers[i], NULL);
    }
    for (int i = 0; i < 2; ++i) {
        pthread_join(readers[i], NULL);
    }

    uint32_t count = 0;
    assert(device_manager_count(mgr, &count) == DEVICE_OK);
    assert(count == 10); // 4 线程 * 20 轮并发写同一批 10 台设备，最终精确 10 条无重复

    device_manager_destroy(mgr);
    printf("[PASS] test_concurrent_discovery_thread_safety\n");
}

int main(void) {
    test_subscribe_wiring();
    test_light_and_sensor_discovery_and_dedup();
    test_invalid_and_edge_cases();
    test_concurrent_discovery_thread_safety();
    printf("All MQTT discovery tests PASSED!\n");
    return 0;
}
