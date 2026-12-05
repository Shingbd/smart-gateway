#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "message_router.h"
#include "unified_converter.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void sleep_ms(uint32_t ms) {
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000);
    ts.tv_nsec = (long)((ms % 1000) * 1000000L);
    nanosleep(&ts, NULL);
}

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static unified_device_data_t make_number_msg(uint32_t device_id, float value) {
    unified_device_data_t d;
    memset(&d, 0, sizeof(d));
    d.device_id = device_id;
    d.device_type = DEVICE_TYPE_NUMBER;
    d.src_protocol = PROTOCOL_MQTT;
    d.data.number_data.value = value;
    d.quality = DATA_QUALITY_GOOD;
    return d;
}

/* Mock 目标协议回调：记录 worker 实际出队并路由的顺序 */
#define MAX_RECORDED_EVENTS 512
static pthread_mutex_t g_record_mutex = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_recorded_values[MAX_RECORDED_EVENTS];
static size_t g_recorded_count = 0;

static void reset_recorded_events(void) {
    pthread_mutex_lock(&g_record_mutex);
    g_recorded_count = 0;
    memset(g_recorded_values, 0, sizeof(g_recorded_values));
    pthread_mutex_unlock(&g_record_mutex);
}

static conversion_result_t mock_modbus_from_unified(const unified_device_data_t* src,
                                                    protocol_raw_data_t* dst) {
    memset(dst, 0, sizeof(*dst));
    dst->protocol = PROTOCOL_MODBUS;

    pthread_mutex_lock(&g_record_mutex);
    if (g_recorded_count < MAX_RECORDED_EVENTS) {
        g_recorded_values[g_recorded_count++] = (uint32_t)src->data.number_data.value;
    }
    pthread_mutex_unlock(&g_record_mutex);
    return CONVERT_SUCCESS;
}

/* 测试 1：令牌桶限流（无限制、默认突发、按速率补给、上限钳制、不阻塞） */
static void test_token_bucket_unit(void) {
    printf("[TEST] 1. 令牌桶限流单元测试...\n");

    // 1.1 max_rate == 0 无限制
    message_route_rule_t unlimited;
    router_create_mqtt_to_modbus_rule(&unlimited, 1, 100, 200);
    unlimited.max_rate = 0;
    for (int i = 0; i < 100; i++) {
        assert(router_check_rate_limit(&unlimited) == true);
    }
    assert(unlimited.rate_limited_count == 0);

    // 1.2 默认突发（max_rate = 3 次/分钟，rate_burst = 0 -> 默认容量 = 3）
    message_route_rule_t slow_rule;
    router_create_mqtt_to_modbus_rule(&slow_rule, 2, 101, 201);
    slow_rule.max_rate = 3;
    slow_rule.rate_burst = 0;

    uint64_t t0 = now_ms();
    assert(router_check_rate_limit(&slow_rule) == true);
    assert(router_check_rate_limit(&slow_rule) == true);
    assert(router_check_rate_limit(&slow_rule) == true);
    assert(router_check_rate_limit(&slow_rule) == false); // 第4次被拒绝
    assert(router_check_rate_limit(&slow_rule) == false); // 第5次被拒绝
    uint64_t elapsed = now_ms() - t0;
    assert(elapsed < 50); // 绝不阻塞等待
    assert(slow_rule.rate_limited_count == 2);

    // 1.3 速率补给与容量上限钳制（max_rate = 600 次/分钟 = 10 令牌/秒，burst = 2）
    message_route_rule_t refill_rule;
    router_create_mqtt_to_modbus_rule(&refill_rule, 3, 102, 202);
    refill_rule.max_rate = 600; // 10 tokens/sec
    refill_rule.rate_burst = 2;

    assert(router_check_rate_limit(&refill_rule) == true);
    assert(router_check_rate_limit(&refill_rule) == true);
    assert(router_check_rate_limit(&refill_rule) == false);

    // 等待 150ms -> 应补给约 1.5 个令牌 -> 允许 1 次，第 2 次拒绝
    sleep_ms(150);
    assert(router_check_rate_limit(&refill_rule) == true);
    assert(router_check_rate_limit(&refill_rule) == false);

    // 等待 350ms -> 理论补给 3.5 个令牌，但应钳制在 capacity = 2 -> 允许 2 次，第 3 次拒绝
    sleep_ms(350);
    assert(router_check_rate_limit(&refill_rule) == true);
    assert(router_check_rate_limit(&refill_rule) == true);
    assert(router_check_rate_limit(&refill_rule) == false);

    printf("[PASS] 1. 令牌桶限流单元测试通过\n");
}

/* 测试 2：按规则维度隔离限流 + router_process_message 集成计数 */
static void test_per_rule_rate_limit_integration(void) {
    printf("[TEST] 2. 按规则粒度限流与计数集成测试...\n");

    protocol_converter_t* converter = NULL;
    assert(protocol_converter_create(&converter) == CONVERT_SUCCESS);

    message_router_t* router = NULL;
    assert(message_router_create(&router, converter) == CONVERT_SUCCESS);

    message_route_rule_t rule_a, rule_b;
    router_create_mqtt_to_modbus_rule(&rule_a, 10, 1001, 2001);
    rule_a.max_rate = 2; // 突发 2 条

    router_create_mqtt_to_modbus_rule(&rule_b, 11, 1002, 2002);
    rule_b.max_rate = 4; // 突发 4 条

    assert(router_add_rule(router, &rule_a) == CONVERT_SUCCESS);
    assert(router_add_rule(router, &rule_b) == CONVERT_SUCCESS);

    unified_device_data_t msg_a = make_number_msg(1001, 1.0f);
    unified_device_data_t msg_b = make_number_msg(1002, 2.0f);

    // 规则 A 消费完 2 个令牌后被拒绝
    assert(router_process_message(router, &msg_a) == CONVERT_SUCCESS);
    assert(router_process_message(router, &msg_a) == CONVERT_SUCCESS);
    assert(router_process_message(router, &msg_a) == CONVERT_ERROR_PERMISSION_DENIED);
    assert(router_process_message(router, &msg_a) == CONVERT_ERROR_PERMISSION_DENIED);

    // 规则 B 桶独立，不受规则 A 影响
    for (int i = 0; i < 4; i++) {
        assert(router_process_message(router, &msg_b) == CONVERT_SUCCESS);
    }
    assert(router_process_message(router, &msg_b) == CONVERT_ERROR_PERMISSION_DENIED);

    uint32_t total = 0, routed = 0, dropped = 0;
    size_t qsize = 0;
    router_get_statistics(router, &total, &routed, &dropped, &qsize);
    assert(total == 9);
    assert(dropped == 3);
    assert(qsize == 6);
    assert(router->rate_limited_messages == 3);

    message_route_rule_t* found_a = NULL;
    assert(router_find_rule(router, 10, &found_a) == CONVERT_SUCCESS);
    assert(found_a->rate_limited_count == 2);

    message_router_destroy(router);
    protocol_converter_destroy(converter);
    printf("[PASS] 2. 按规则粒度限流与计数集成测试通过\n");
}

/* 测试 3：二叉堆优先队列（空/单元素/满/优先级排序/同优先级稳定 FIFO/随机压力） */
static void test_binary_heap_priority_queue(void) {
    printf("[TEST] 3. 二叉堆优先队列与边界/稳定性测试...\n");

    protocol_converter_t* converter = NULL;
    assert(protocol_converter_create(&converter) == CONVERT_SUCCESS);

    message_router_t* router = NULL;
    assert(message_router_create(&router, converter) == CONVERT_SUCCESS);

    // 3.1 空堆边界
    assert(router_dequeue_message(router) == NULL);
    router_clear_queue(router);

    // 3.2 单元素边界
    message_route_rule_t r_low, r_norm, r_high, r_crit;
    router_create_mqtt_to_modbus_rule(&r_low, 1, 1, 1);
    r_low.priority = ROUTE_PRIORITY_LOW;
    router_create_mqtt_to_modbus_rule(&r_norm, 2, 2, 2);
    r_norm.priority = ROUTE_PRIORITY_NORMAL;
    router_create_mqtt_to_modbus_rule(&r_high, 3, 3, 3);
    r_high.priority = ROUTE_PRIORITY_HIGH;
    router_create_mqtt_to_modbus_rule(&r_crit, 4, 4, 4);
    r_crit.priority = ROUTE_PRIORITY_CRITICAL;

    unified_device_data_t single = make_number_msg(42, 42.0f);
    assert(router_enqueue_message(router, &single, &r_high) == CONVERT_SUCCESS);
    message_queue_item_t* popped = router_dequeue_message(router);
    assert(popped != NULL && popped->data.device_id == 42 && popped->priority == ROUTE_PRIORITY_HIGH);
    free(popped);
    assert(router_dequeue_message(router) == NULL);

    // 3.3 混合优先级 + 同优先级稳定 FIFO
    struct {
        message_route_rule_t* rule;
        uint32_t tag;
    } inputs[] = {
        {&r_low,  101},
        {&r_norm, 201},
        {&r_crit, 401},
        {&r_high, 301},
        {&r_low,  102},
        {&r_crit, 402},
        {&r_norm, 202},
        {&r_high, 302},
        {&r_crit, 403},
        {&r_low,  103},
    };
    const uint32_t expected_tags[] = {401, 402, 403, 301, 302, 201, 202, 101, 102, 103};

    for (size_t i = 0; i < sizeof(inputs) / sizeof(inputs[0]); i++) {
        unified_device_data_t d = make_number_msg(inputs[i].tag, (float)inputs[i].tag);
        assert(router_enqueue_message(router, &d, inputs[i].rule) == CONVERT_SUCCESS);
    }

    for (size_t i = 0; i < sizeof(expected_tags) / sizeof(expected_tags[0]); i++) {
        message_queue_item_t* item = router_dequeue_message(router);
        assert(item != NULL);
        assert(item->data.device_id == expected_tags[i]);
        free(item);
    }
    assert(router_dequeue_message(router) == NULL);

    // 3.4 满队列边界（max_queue_size = 4）
    router->max_queue_size = 4;
    for (uint32_t i = 0; i < 4; i++) {
        unified_device_data_t d = make_number_msg(i + 1, (float)(i + 1));
        message_route_rule_t* r = (i == 3) ? &r_crit : &r_low;
        assert(router_enqueue_message(router, &d, r) == CONVERT_SUCCESS);
    }
    unified_device_data_t extra = make_number_msg(99, 99.0f);
    assert(router_enqueue_message(router, &extra, &r_crit) == CONVERT_ERROR_BUFFER_OVERFLOW);
    assert(router_enqueue_message(router, &extra, &r_crit) == CONVERT_ERROR_BUFFER_OVERFLOW);
    assert(router->queue_overflows == 2);
    assert(router->queue_size == 4);

    // 验证满队列后最高优先级仍在堆顶
    popped = router_dequeue_message(router);
    assert(popped != NULL && popped->data.device_id == 4 && popped->priority == ROUTE_PRIORITY_CRITICAL);
    free(popped);
    router_clear_queue(router);
    assert(router->queue_size == 0);

    // 3.5 随机化压力测试（500 元素：验证优先级降序 + 同优先级 seq 严格递增）
    router->max_queue_size = 1000;
    message_route_rule_t* rules_arr[4] = {&r_low, &r_norm, &r_high, &r_crit};
    srand(12345);
    for (int i = 0; i < 500; i++) {
        int p = rand() % 4;
        unified_device_data_t d = make_number_msg((uint32_t)i, (float)i);
        assert(router_enqueue_message(router, &d, rules_arr[p]) == CONVERT_SUCCESS);
    }

    route_priority_t prev_prio = ROUTE_PRIORITY_CRITICAL;
    uint64_t prev_seq = 0;
    bool first = true;
    int popped_count = 0;
    while ((popped = router_dequeue_message(router)) != NULL) {
        if (!first) {
            assert(popped->priority <= prev_prio);
            if (popped->priority == prev_prio) {
                assert(popped->seq > prev_seq);
            }
        }
        prev_prio = popped->priority;
        prev_seq = popped->seq;
        first = false;
        popped_count++;
        free(popped);
    }
    assert(popped_count == 500);

    message_router_destroy(router);
    protocol_converter_destroy(converter);
    printf("[PASS] 3. 二叉堆优先队列与边界/稳定性测试通过\n");
}

/* 测试 4：worker 线程按优先级消费（真实 pthread + cond 唤醒） */
static void test_worker_thread_priority_dispatch(void) {
    printf("[TEST] 4. Worker 线程按优先级出队分发测试...\n");

    protocol_converter_t* converter = NULL;
    assert(protocol_converter_create(&converter) == CONVERT_SUCCESS);
    converter->from_unified[PROTOCOL_MODBUS] = mock_modbus_from_unified;

    message_router_t* router = NULL;
    assert(message_router_create(&router, converter) == CONVERT_SUCCESS);

    message_route_rule_t r_low, r_norm, r_high, r_crit;
    router_create_mqtt_to_modbus_rule(&r_low, 1, 10, 10);
    r_low.priority = ROUTE_PRIORITY_LOW;
    router_create_mqtt_to_modbus_rule(&r_norm, 2, 20, 20);
    r_norm.priority = ROUTE_PRIORITY_NORMAL;
    router_create_mqtt_to_modbus_rule(&r_high, 3, 30, 30);
    r_high.priority = ROUTE_PRIORITY_HIGH;
    router_create_mqtt_to_modbus_rule(&r_crit, 4, 40, 40);
    r_crit.priority = ROUTE_PRIORITY_CRITICAL;

    assert(router_add_rule(router, &r_low) == CONVERT_SUCCESS);
    assert(router_add_rule(router, &r_norm) == CONVERT_SUCCESS);
    assert(router_add_rule(router, &r_high) == CONVERT_SUCCESS);
    assert(router_add_rule(router, &r_crit) == CONVERT_SUCCESS);

    reset_recorded_events();

    // 在 worker 启动前先入队 6 条不同优先级消息，确保全部进入二叉堆后再由 worker 出队
    unified_device_data_t m1 = make_number_msg(10, 11.0f); // LOW #1
    unified_device_data_t m2 = make_number_msg(20, 21.0f); // NORMAL #1
    unified_device_data_t m3 = make_number_msg(30, 31.0f); // HIGH #1
    unified_device_data_t m4 = make_number_msg(40, 41.0f); // CRITICAL #1
    unified_device_data_t m5 = make_number_msg(10, 12.0f); // LOW #2
    unified_device_data_t m6 = make_number_msg(40, 42.0f); // CRITICAL #2

    assert(router_process_message(router, &m1) == CONVERT_SUCCESS);
    assert(router_process_message(router, &m2) == CONVERT_SUCCESS);
    assert(router_process_message(router, &m3) == CONVERT_SUCCESS);
    assert(router_process_message(router, &m4) == CONVERT_SUCCESS);
    assert(router_process_message(router, &m5) == CONVERT_SUCCESS);
    assert(router_process_message(router, &m6) == CONVERT_SUCCESS);

    assert(router_start(router) == CONVERT_SUCCESS);

    // 等待 worker 消费完毕
    for (int i = 0; i < 100; i++) {
        uint32_t total = 0, routed = 0, dropped = 0;
        size_t qsize = 0;
        router_get_statistics(router, &total, &routed, &dropped, &qsize);
        if (routed == 6 && qsize == 0) break;
        sleep_ms(10);
    }

    router_stop(router);

    const uint32_t expected_order[6] = {41, 42, 31, 21, 11, 12};
    assert(g_recorded_count == 6);
    for (size_t i = 0; i < 6; i++) {
        assert(g_recorded_values[i] == expected_order[i]);
    }

    message_router_destroy(router);
    protocol_converter_destroy(converter);
    printf("[PASS] 4. Worker 线程按优先级出队分发测试通过\n");
}

/* 测试 5：多线程并发生产 + 限流 + worker 消费压力测试 */
typedef struct {
    message_router_t* router;
    uint32_t device_id;
    int count;
    int accepted;
    int rejected;
} producer_arg_t;

static void* producer_thread_fn(void* arg) {
    producer_arg_t* p = (producer_arg_t*)arg;
    for (int i = 0; i < p->count; i++) {
        unified_device_data_t msg = make_number_msg(p->device_id, (float)(p->device_id * 100 + i));
        conversion_result_t res = router_process_message(p->router, &msg);
        if (res == CONVERT_SUCCESS) {
            p->accepted++;
        } else {
            p->rejected++;
        }
    }
    return NULL;
}

static void test_concurrent_producers_and_worker(void) {
    printf("[TEST] 5. 多线程并发生产 + 限流 + worker 消费测试...\n");

    protocol_converter_t* converter = NULL;
    assert(protocol_converter_create(&converter) == CONVERT_SUCCESS);
    converter->from_unified[PROTOCOL_MODBUS] = mock_modbus_from_unified;

    message_router_t* router = NULL;
    assert(message_router_create(&router, converter) == CONVERT_SUCCESS);

    // 规则 1：限流（burst=10, rate=10次/分）
    message_route_rule_t r1;
    router_create_mqtt_to_modbus_rule(&r1, 100, 501, 601);
    r1.priority = ROUTE_PRIORITY_HIGH;
    r1.max_rate = 10;
    assert(router_add_rule(router, &r1) == CONVERT_SUCCESS);

    // 规则 2：不限流
    message_route_rule_t r2;
    router_create_mqtt_to_modbus_rule(&r2, 101, 502, 602);
    r2.priority = ROUTE_PRIORITY_NORMAL;
    r2.max_rate = 0;
    assert(router_add_rule(router, &r2) == CONVERT_SUCCESS);

    reset_recorded_events();
    assert(router_start(router) == CONVERT_SUCCESS);

    producer_arg_t args[4] = {
        {router, 501, 25, 0, 0},
        {router, 501, 25, 0, 0},
        {router, 502, 40, 0, 0},
        {router, 502, 40, 0, 0},
    };
    pthread_t threads[4];
    for (int i = 0; i < 4; i++) {
        assert(pthread_create(&threads[i], NULL, producer_thread_fn, &args[i]) == 0);
    }
    for (int i = 0; i < 4; i++) {
        pthread_join(threads[i], NULL);
    }

    int total_accepted = 0, total_rejected = 0;
    for (int i = 0; i < 4; i++) {
        total_accepted += args[i].accepted;
        total_rejected += args[i].rejected;
    }

    // 等待 worker 处理完所有入队消息
    for (int i = 0; i < 200; i++) {
        uint32_t total = 0, routed = 0, dropped = 0;
        size_t qsize = 0;
        router_get_statistics(router, &total, &routed, &dropped, &qsize);
        if (routed == (uint32_t)total_accepted && qsize == 0) break;
        sleep_ms(10);
    }

    uint32_t total = 0, routed = 0, dropped = 0;
    size_t qsize = 0;
    router_get_statistics(router, &total, &routed, &dropped, &qsize);

    // 规则 1 突发 10 条，两个线程共发 50 条 -> 至多通过 10~11 条（极短时间内几乎为 10 条）
    int r1_accepted = args[0].accepted + args[1].accepted;
    int r2_accepted = args[2].accepted + args[3].accepted;
    assert(r1_accepted >= 10 && r1_accepted <= 11);
    assert(r2_accepted == 80);
    assert(total == 130);
    assert(routed == (uint32_t)total_accepted);
    assert(dropped == (uint32_t)total_rejected);
    assert(qsize == 0);

    router_stop(router);
    message_router_destroy(router);
    protocol_converter_destroy(converter);
    printf("[PASS] 5. 多线程并发测试通过 (rule1通过=%d/50, rule2通过=%d/80, 限流拒绝=%d)\n",
           r1_accepted, r2_accepted, total_rejected);
}

/* 测试 6：运行期规则增删改与令牌桶/指针安全 */
static void test_dynamic_rule_updates(void) {
    printf("[TEST] 6. 运行期规则更新与内存指针安全测试...\n");

    protocol_converter_t* converter = NULL;
    assert(protocol_converter_create(&converter) == CONVERT_SUCCESS);

    message_router_t* router = NULL;
    assert(message_router_create(&router, converter) == CONVERT_SUCCESS);

    message_route_rule_t r1;
    router_create_mqtt_to_modbus_rule(&r1, 1, 701, 801);
    r1.max_rate = 1;
    r1.priority = ROUTE_PRIORITY_LOW;
    assert(router_add_rule(router, &r1) == CONVERT_SUCCESS);

    unified_device_data_t m1 = make_number_msg(701, 1.0f);
    assert(router_process_message(router, &m1) == CONVERT_SUCCESS);
    assert(router_process_message(router, &m1) == CONVERT_ERROR_PERMISSION_DENIED);

    // 连续追加多条规则触发 rules 数组 realloc，验证已入队项的 rule 指针仍有效
    for (uint32_t id = 2; id <= 20; id++) {
        message_route_rule_t rx;
        router_create_mqtt_to_modbus_rule(&rx, id, 700 + id, 800 + id);
        assert(router_add_rule(router, &rx) == CONVERT_SUCCESS);
    }

    message_queue_item_t* item = router_dequeue_message(router);
    assert(item != NULL);
    assert(item->rule != NULL && item->rule->rule_id == 1);
    free(item);

    // 动态调高限速，验证令牌桶重新初始化生效
    r1.max_rate = 3;
    assert(router_update_rule(router, &r1) == CONVERT_SUCCESS);
    assert(router_process_message(router, &m1) == CONVERT_SUCCESS);
    assert(router_process_message(router, &m1) == CONVERT_SUCCESS);
    assert(router_process_message(router, &m1) == CONVERT_SUCCESS);
    assert(router_process_message(router, &m1) == CONVERT_ERROR_PERMISSION_DENIED);

    // 删除规则 1 后，堆中已缓存项的 item->rule 应被置 NULL（无悬垂指针）
    assert(router_remove_rule(router, 1) == CONVERT_SUCCESS);
    item = router_dequeue_message(router);
    assert(item != NULL && item->rule == NULL && item->rule_id == 1);
    free(item);

    message_router_destroy(router);
    protocol_converter_destroy(converter);
    printf("[PASS] 6. 运行期规则更新与内存指针安全测试通过\n");
}

int main(void) {
    test_token_bucket_unit();
    test_per_rule_rate_limit_integration();
    test_binary_heap_priority_queue();
    test_worker_thread_priority_dispatch();
    test_concurrent_producers_and_worker();
    test_dynamic_rule_updates();
    printf("\n=== 所有 message_router 单元测试全部通过 ===\n");
    return 0;
}
