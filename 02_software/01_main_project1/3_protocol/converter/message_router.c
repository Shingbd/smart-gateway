#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "message_router.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>

#define ROUTER_DEFAULT_MAX_QUEUE_SIZE 1000
#define ROUTER_HEAP_INITIAL_CAPACITY  16

// 内部函数声明
static void router_apply_conversion(const unified_device_data_t* src,
                                  unified_device_data_t* dst,
                                  const message_route_rule_t* rule);

static void router_update_rule_statistics(message_route_rule_t* rule, bool success);

static uint64_t router_monotonic_ns(void);
static void router_token_bucket_init(message_route_rule_t* rule);

static bool router_heap_item_higher(const message_queue_item_t* a,
                                    const message_queue_item_t* b);
static void router_heap_sift_up(message_router_t* router, size_t idx);
static void router_heap_sift_down(message_router_t* router, size_t idx);
static bool router_heap_ensure_capacity(message_router_t* router, size_t min_cap);
static conversion_result_t router_enqueue_locked(message_router_t* router,
                                                 const unified_device_data_t* data,
                                                 message_route_rule_t* rule);
static message_queue_item_t* router_dequeue_locked(message_router_t* router);
static void router_sleep_ms(uint32_t delay_ms);

// 单调时钟（纳秒）
static uint64_t router_monotonic_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

// 毫秒级休眠（POSIX nanosleep）
static void router_sleep_ms(uint32_t delay_ms) {
    struct timespec req;
    req.tv_sec = (time_t)(delay_ms / 1000);
    req.tv_nsec = (long)((delay_ms % 1000) * 1000000L);
    while (nanosleep(&req, &req) == -1 && errno == EINTR) {
        // 被信号中断时继续休眠剩余时间
    }
}

// 初始化路由规则的令牌桶
// 速率语义：max_rate 为「次/分钟」（0 表示无限制），换算补给速率 refill_rate = max_rate / 60.0 (令牌/秒)
// 突发容量（burst）：优先使用 rate_burst，若为 0 则默认等于 max_rate（即 1 分钟配额，保证 max_rate>=1 时容量>=1）
static void router_token_bucket_init(message_route_rule_t* rule) {
    if (!rule) return;

    memset(&rule->rate_limiter, 0, sizeof(rule->rate_limiter));
    if (rule->max_rate == 0) {
        return;
    }

    double capacity = (rule->rate_burst > 0) ? (double)rule->rate_burst : (double)rule->max_rate;
    rule->rate_limiter.capacity = capacity;
    rule->rate_limiter.tokens = capacity;
    rule->rate_limiter.refill_rate = (double)rule->max_rate / 60.0;
    rule->rate_limiter.last_refill_ns = router_monotonic_ns();
    rule->rate_limiter.initialized = true;
}

// 二叉堆优先级比较：返回 true 表示 a 应先于 b 出队
// 1. priority 数值越大优先级越高：CRITICAL(3) > HIGH(2) > NORMAL(1) > LOW(0)
// 2. 同优先级按 seq 升序（先入先出，稳定排序）
static bool router_heap_item_higher(const message_queue_item_t* a,
                                    const message_queue_item_t* b) {
    if (a->priority != b->priority) {
        return a->priority > b->priority;
    }
    return a->seq < b->seq;
}

// 二叉堆上浮：O(log n)
static void router_heap_sift_up(message_router_t* router, size_t idx) {
    while (idx > 0) {
        size_t parent = (idx - 1) / 2;
        if (router_heap_item_higher(router->heap[idx], router->heap[parent])) {
            message_queue_item_t* tmp = router->heap[idx];
            router->heap[idx] = router->heap[parent];
            router->heap[parent] = tmp;
            idx = parent;
        } else {
            break;
        }
    }
}

// 二叉堆下沉：O(log n)
static void router_heap_sift_down(message_router_t* router, size_t idx) {
    size_t n = router->queue_size;
    while (true) {
        size_t left = 2 * idx + 1;
        size_t right = 2 * idx + 2;
        size_t best = idx;

        if (left < n && router_heap_item_higher(router->heap[left], router->heap[best])) {
            best = left;
        }
        if (right < n && router_heap_item_higher(router->heap[right], router->heap[best])) {
            best = right;
        }
        if (best == idx) {
            break;
        }

        message_queue_item_t* tmp = router->heap[idx];
        router->heap[idx] = router->heap[best];
        router->heap[best] = tmp;
        idx = best;
    }
}

// 按需扩容二叉堆底层数组（上限为 max_queue_size）
static bool router_heap_ensure_capacity(message_router_t* router, size_t min_cap) {
    if (router->heap_capacity >= min_cap) {
        return true;
    }

    size_t new_cap = router->heap_capacity == 0
                         ? ROUTER_HEAP_INITIAL_CAPACITY
                         : router->heap_capacity * 2;
    if (new_cap < min_cap) {
        new_cap = min_cap;
    }
    if (router->max_queue_size > 0 && new_cap > router->max_queue_size) {
        new_cap = router->max_queue_size;
    }

    message_queue_item_t** new_heap = realloc(router->heap,
                                              new_cap * sizeof(message_queue_item_t*));
    if (!new_heap) {
        return false;
    }

    router->heap = new_heap;
    router->heap_capacity = new_cap;
    return true;
}

// 内部入队（调用方必须持有 router->queue_mutex）
static conversion_result_t router_enqueue_locked(message_router_t* router,
                                                 const unified_device_data_t* data,
                                                 message_route_rule_t* rule) {
    if (!router || !data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    // 检查队列容量上限，满则立即拒绝并计数（不阻塞生产线程）
    if (router->queue_size >= router->max_queue_size) {
        router->queue_overflows++;
        printf("[ROUTER] 优先级队列已满(%zu/%zu)，丢弃消息\n",
               router->queue_size, router->max_queue_size);
        return CONVERT_ERROR_BUFFER_OVERFLOW;
    }

    if (!router_heap_ensure_capacity(router, router->queue_size + 1)) {
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    // 创建队列项
    message_queue_item_t* item = malloc(sizeof(message_queue_item_t));
    if (!item) {
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    memcpy(&item->data, data, sizeof(unified_device_data_t));
    item->rule = rule;
    item->rule_id = rule ? rule->rule_id : 0;
    item->priority = rule ? rule->priority : ROUTE_PRIORITY_NORMAL;
    item->seq = router->next_seq++;
    item->timestamp = (uint32_t)time(NULL);
    item->retry_count = 0;

    // 插入二叉堆尾部并上浮
    router->heap[router->queue_size] = item;
    router->queue_size++;
    router_heap_sift_up(router, router->queue_size - 1);

    return CONVERT_SUCCESS;
}

// 内部出队（调用方必须持有 router->queue_mutex）
static message_queue_item_t* router_dequeue_locked(message_router_t* router) {
    if (!router || router->queue_size == 0) {
        return NULL;
    }

    message_queue_item_t* top = router->heap[0];
    router->queue_size--;

    if (router->queue_size > 0) {
        router->heap[0] = router->heap[router->queue_size];
        router->heap[router->queue_size] = NULL;
        router_heap_sift_down(router, 0);
    } else {
        router->heap[0] = NULL;
    }

    return top;
}

// 创建消息路由器
conversion_result_t message_router_create(message_router_t** router,
                                         protocol_converter_t* converter) {
    if (!router || !converter) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    message_router_t* r = malloc(sizeof(message_router_t));
    if (!r) {
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    memset(r, 0, sizeof(message_router_t));

    r->converter = converter;
    r->max_queue_size = ROUTER_DEFAULT_MAX_QUEUE_SIZE; // 默认最大队列大小
    r->running = false;

    // 初始化互斥锁和条件变量
    if (pthread_mutex_init(&r->queue_mutex, NULL) != 0) {
        free(r);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    if (pthread_cond_init(&r->queue_cond, NULL) != 0) {
        pthread_mutex_destroy(&r->queue_mutex);
        free(r);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    *router = r;
    printf("[ROUTER] 消息路由器创建成功\n");
    return CONVERT_SUCCESS;
}

// 销毁消息路由器
void message_router_destroy(message_router_t* router) {
    if (!router) return;

    // 停止工作线程
    router_stop(router);

    // 清理队列
    router_clear_queue(router);

    // 释放二叉堆底层数组
    if (router->heap) {
        free(router->heap);
        router->heap = NULL;
        router->heap_capacity = 0;
    }

    // 释放规则
    if (router->rules) {
        free(router->rules);
        router->rules = NULL;
        router->rule_count = 0;
    }

    // 销毁同步对象
    pthread_mutex_destroy(&router->queue_mutex);
    pthread_cond_destroy(&router->queue_cond);

    free(router);
    printf("[ROUTER] 消息路由器已销毁\n");
}

// 启动路由器
conversion_result_t router_start(message_router_t* router) {
    if (!router) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&router->queue_mutex);
    if (router->running) {
        pthread_mutex_unlock(&router->queue_mutex);
        return CONVERT_ERROR_DATA_FORMAT;
    }

    router->running = true;
    pthread_mutex_unlock(&router->queue_mutex);

    // 创建工作线程
    if (pthread_create(&router->worker_thread, NULL, router_worker_thread, router) != 0) {
        pthread_mutex_lock(&router->queue_mutex);
        router->running = false;
        pthread_mutex_unlock(&router->queue_mutex);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    printf("[ROUTER] 消息路由器启动成功\n");
    return CONVERT_SUCCESS;
}

// 停止路由器
void router_stop(message_router_t* router) {
    if (!router) return;

    pthread_mutex_lock(&router->queue_mutex);
    if (!router->running) {
        pthread_mutex_unlock(&router->queue_mutex);
        return;
    }
    router->running = false;
    pthread_cond_broadcast(&router->queue_cond);
    pthread_mutex_unlock(&router->queue_mutex);

    // 等待线程结束
    pthread_join(router->worker_thread, NULL);

    printf("[ROUTER] 消息路由器已停止\n");
}

// 添加路由规则
conversion_result_t router_add_rule(message_router_t* router,
                                  const message_route_rule_t* rule) {
    if (!router || !rule) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&router->queue_mutex);

    // 检查规则是否已存在
    for (size_t i = 0; i < router->rule_count; i++) {
        if (router->rules[i].rule_id == rule->rule_id) {
            pthread_mutex_unlock(&router->queue_mutex);
            return CONVERT_ERROR_DATA_FORMAT; // 规则已存在
        }
    }

    // 扩展规则数组
    message_route_rule_t* old_rules = router->rules;
    size_t old_count = router->rule_count;
    message_route_rule_t* new_rules = realloc(router->rules,
                                             (router->rule_count + 1) * sizeof(message_route_rule_t));
    if (!new_rules) {
        pthread_mutex_unlock(&router->queue_mutex);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    // 若 realloc 迁移了内存，同步修正堆中队列项缓存的 rule 指针
    if (old_rules && new_rules != old_rules) {
        for (size_t i = 0; i < router->queue_size; i++) {
            message_queue_item_t* item = router->heap[i];
            if (item && item->rule >= old_rules && item->rule < old_rules + old_count) {
                ptrdiff_t offset = item->rule - old_rules;
                item->rule = new_rules + offset;
            }
        }
    }

    router->rules = new_rules;
    router->rules[router->rule_count] = *rule;
    router_token_bucket_init(&router->rules[router->rule_count]);
    router->rule_count++;

    pthread_mutex_unlock(&router->queue_mutex);

    printf("[ROUTER] 添加路由规则: ID=%u, 类型=%s, 优先级=%s, 限速=%u次/分\n",
           rule->rule_id,
           route_type_to_string(rule->type),
           route_priority_to_string(rule->priority),
           rule->max_rate);
    return CONVERT_SUCCESS;
}

// 移除路由规则
conversion_result_t router_remove_rule(message_router_t* router,
                                     uint32_t rule_id) {
    if (!router) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&router->queue_mutex);

    size_t found = router->rule_count;
    for (size_t i = 0; i < router->rule_count; i++) {
        if (router->rules[i].rule_id == rule_id) {
            found = i;
            break;
        }
    }

    if (found == router->rule_count) {
        pthread_mutex_unlock(&router->queue_mutex);
        return CONVERT_ERROR_DEVICE_NOT_FOUND;
    }

    message_route_rule_t* removed_ptr = &router->rules[found];
    message_route_rule_t* end_ptr = router->rules + router->rule_count;

    // 修正堆中指向该规则及其后续元素的指针
    for (size_t i = 0; i < router->queue_size; i++) {
        message_queue_item_t* item = router->heap[i];
        if (!item || !item->rule) continue;
        if (item->rule == removed_ptr) {
            item->rule = NULL;
        } else if (item->rule > removed_ptr && item->rule < end_ptr) {
            item->rule--;
        }
    }

    if (found + 1 < router->rule_count) {
        memmove(&router->rules[found],
                &router->rules[found + 1],
                (router->rule_count - found - 1) * sizeof(message_route_rule_t));
    }
    router->rule_count--;

    pthread_mutex_unlock(&router->queue_mutex);
    return CONVERT_SUCCESS;
}

// 更新路由规则
conversion_result_t router_update_rule(message_router_t* router,
                                     const message_route_rule_t* rule) {
    if (!router || !rule) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&router->queue_mutex);

    for (size_t i = 0; i < router->rule_count; i++) {
        if (router->rules[i].rule_id == rule->rule_id) {
            uint32_t old_rate = router->rules[i].max_rate;
            uint32_t old_burst = router->rules[i].rate_burst;
            route_token_bucket_t old_bucket = router->rules[i].rate_limiter;

            router->rules[i] = *rule;
            if (old_rate == rule->max_rate && old_burst == rule->rate_burst && old_bucket.initialized) {
                router->rules[i].rate_limiter = old_bucket;
            } else {
                router_token_bucket_init(&router->rules[i]);
            }

            pthread_mutex_unlock(&router->queue_mutex);
            return CONVERT_SUCCESS;
        }
    }

    pthread_mutex_unlock(&router->queue_mutex);
    return CONVERT_ERROR_DEVICE_NOT_FOUND;
}

// 查找路由规则
conversion_result_t router_find_rule(message_router_t* router,
                                   uint32_t rule_id,
                                   message_route_rule_t** rule) {
    if (!router || !rule) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&router->queue_mutex);
    for (size_t i = 0; i < router->rule_count; i++) {
        if (router->rules[i].rule_id == rule_id) {
            *rule = &router->rules[i];
            pthread_mutex_unlock(&router->queue_mutex);
            return CONVERT_SUCCESS;
        }
    }
    pthread_mutex_unlock(&router->queue_mutex);

    *rule = NULL;
    return CONVERT_ERROR_DEVICE_NOT_FOUND;
}

// 启用/禁用路由规则
conversion_result_t router_enable_rule(message_router_t* router,
                                     uint32_t rule_id,
                                     bool enabled) {
    if (!router) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&router->queue_mutex);
    for (size_t i = 0; i < router->rule_count; i++) {
        if (router->rules[i].rule_id == rule_id) {
            router->rules[i].enabled = enabled;
            pthread_mutex_unlock(&router->queue_mutex);
            return CONVERT_SUCCESS;
        }
    }
    pthread_mutex_unlock(&router->queue_mutex);
    return CONVERT_ERROR_DEVICE_NOT_FOUND;
}

// 修改路由规则优先级
conversion_result_t router_set_rule_priority(message_router_t* router,
                                            uint32_t rule_id,
                                            route_priority_t priority) {
    if (!router) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&router->queue_mutex);
    for (size_t i = 0; i < router->rule_count; i++) {
        if (router->rules[i].rule_id == rule_id) {
            router->rules[i].priority = priority;
            pthread_mutex_unlock(&router->queue_mutex);
            return CONVERT_SUCCESS;
        }
    }
    pthread_mutex_unlock(&router->queue_mutex);
    return CONVERT_ERROR_DEVICE_NOT_FOUND;
}

// 处理消息
conversion_result_t router_process_message(message_router_t* router,
                                         const unified_device_data_t* data) {
    if (!router || !data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    bool routed = false;
    bool rate_limited = false;
    bool overflowed = false;

    pthread_mutex_lock(&router->queue_mutex);
    router->total_messages++;

    // 查找匹配的规则
    for (size_t i = 0; i < router->rule_count; i++) {
        message_route_rule_t* rule = &router->rules[i];

        if (!rule->enabled) continue;

        // 检查源协议和设备匹配
        if (rule->src_protocol != data->src_protocol &&
            rule->src_protocol != PROTOCOL_MAX) continue;

        if (rule->src_device_id != 0 &&
            rule->src_device_id != data->device_id) continue;

        if (rule->src_device_type != DEVICE_TYPE_MAX &&
            rule->src_device_type != data->device_type) continue;

        // 检查路由条件
        if (!router_match_condition(rule, data)) continue;

        // 检查令牌桶速率限制（不阻塞生产线程）
        if (!router_check_rate_limit(rule)) {
            router->rate_limited_messages++;
            rate_limited = true;
            printf("[ROUTER] 规则%u触发令牌桶限流，拒绝消息 (限流累计=%u)\n",
                   rule->rule_id, rule->rate_limited_count);
            continue;
        }

        // 更新规则统计
        rule->match_count++;
        rule->last_match_time = (uint32_t)time(NULL);

        // 将消息加入二叉堆优先级队列
        conversion_result_t result = router_enqueue_locked(router, data, rule);
        if (result == CONVERT_SUCCESS) {
            routed = true;
        } else {
            rule->error_count++;
            if (result == CONVERT_ERROR_BUFFER_OVERFLOW) {
                overflowed = true;
            }
        }

        // 如果是单播路由且已找到匹配，则停止搜索
        if (rule->type == ROUTE_TYPE_UNICAST) {
            break;
        }
    }

    if (!routed) {
        router->dropped_messages++;
    }

    pthread_mutex_unlock(&router->queue_mutex);

    // 唤醒工作线程
    if (routed) {
        pthread_cond_signal(&router->queue_cond);
    }

    if (routed) {
        return CONVERT_SUCCESS;
    }
    if (overflowed) {
        return CONVERT_ERROR_BUFFER_OVERFLOW;
    }
    if (rate_limited) {
        return CONVERT_ERROR_PERMISSION_DENIED;
    }
    return CONVERT_ERROR_DEVICE_NOT_FOUND;
}

// 消息入队（线程安全，按优先级插入二叉堆）
conversion_result_t router_enqueue_message(message_router_t* router,
                                         const unified_device_data_t* data,
                                         message_route_rule_t* rule) {
    if (!router || !data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    pthread_mutex_lock(&router->queue_mutex);
    conversion_result_t result = router_enqueue_locked(router, data, rule);
    pthread_mutex_unlock(&router->queue_mutex);

    if (result == CONVERT_SUCCESS) {
        pthread_cond_signal(&router->queue_cond);
    }

    return result;
}

// 消息出队（线程安全，弹出二叉堆顶最高优先级消息）
message_queue_item_t* router_dequeue_message(message_router_t* router) {
    if (!router) {
        return NULL;
    }

    pthread_mutex_lock(&router->queue_mutex);
    message_queue_item_t* item = router_dequeue_locked(router);
    pthread_mutex_unlock(&router->queue_mutex);

    return item;
}

// 清空队列
void router_clear_queue(message_router_t* router) {
    if (!router) return;

    pthread_mutex_lock(&router->queue_mutex);

    for (size_t i = 0; i < router->queue_size; i++) {
        free(router->heap[i]);
        router->heap[i] = NULL;
    }

    router->queue_size = 0;

    pthread_mutex_unlock(&router->queue_mutex);
}

// 工作线程
void* router_worker_thread(void* arg) {
    message_router_t* router = (message_router_t*)arg;
    if (!router) return NULL;

    printf("[ROUTER] 工作线程启动\n");

    while (true) {
        pthread_mutex_lock(&router->queue_mutex);

        // 等待队列中有消息
        while (router->queue_size == 0 && router->running) {
            pthread_cond_wait(&router->queue_cond, &router->queue_mutex);
        }

        if (!router->running) {
            pthread_mutex_unlock(&router->queue_mutex);
            break;
        }

        // 从二叉堆弹出优先级最高的消息
        message_queue_item_t* item = router_dequeue_locked(router);
        bool has_rule_copy = false;
        message_route_rule_t rule_copy;
        uint32_t rule_id = 0;
        if (item && item->rule) {
            rule_copy = *item->rule;
            rule_id = item->rule_id;
            has_rule_copy = true;
        }
        pthread_mutex_unlock(&router->queue_mutex);

        if (item) {
            conversion_result_t result = CONVERT_ERROR_DATA_FORMAT;
            if (has_rule_copy) {
                result = router_route_message(router, &item->data, &rule_copy);
            }

            pthread_mutex_lock(&router->queue_mutex);
            if (result == CONVERT_SUCCESS) {
                router->routed_messages++;
            }
            if (has_rule_copy) {
                for (size_t i = 0; i < router->rule_count; i++) {
                    if (router->rules[i].rule_id == rule_id) {
                        router_update_rule_statistics(&router->rules[i], result == CONVERT_SUCCESS);
                        break;
                    }
                }
            }
            pthread_mutex_unlock(&router->queue_mutex);

            free(item);
        }
    }

    printf("[ROUTER] 工作线程退出\n");
    return NULL;
}

// 路由消息到目标协议
conversion_result_t router_route_message(message_router_t* router,
                                       const unified_device_data_t* data,
                                       message_route_rule_t* rule) {
    if (!router || !data || !rule) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    conversion_result_t overall_result = CONVERT_SUCCESS;

    // 根据路由类型处理
    switch (rule->type) {
        case ROUTE_TYPE_UNICAST:
            // 单播：发送到指定的单个设备
            if (rule->dst_protocol_count > 0 && rule->dst_device_count > 0) {
                unified_device_data_t target_data = *data;
                router_apply_conversion(data, &target_data, rule);

                for (size_t i = 0; i < rule->dst_protocol_count; i++) {
                    for (size_t j = 0; j < rule->dst_device_count; j++) {
                        target_data.device_id = rule->dst_device_ids[j];
                        target_data.src_protocol = rule->dst_protocols[i];

                        protocol_raw_data_t raw_data;
                        conversion_result_t result = converter_unified_to_protocol(
                            router->converter, &target_data,
                            rule->dst_protocols[i], &raw_data);

                        if (result != CONVERT_SUCCESS) {
                            overall_result = result;
                            printf("[ROUTER] 路由失败: 规则%u, 协议%s\n",
                                   rule->rule_id,
                                   protocol_type_to_string(rule->dst_protocols[i]));
                        }
                    }
                }
            }
            break;

        case ROUTE_TYPE_BROADCAST:
            // 广播：发送到所有目标协议
            for (size_t i = 0; i < rule->dst_protocol_count; i++) {
                unified_device_data_t target_data = *data;
                router_apply_conversion(data, &target_data, rule);

                protocol_raw_data_t raw_data;
                conversion_result_t result = converter_unified_to_protocol(
                    router->converter, &target_data,
                    rule->dst_protocols[i], &raw_data);

                if (result != CONVERT_SUCCESS) {
                    overall_result = result;
                }
            }
            break;

        case ROUTE_TYPE_MULTICAST:
            // 多播：发送到指定的多个设备
            for (size_t i = 0; i < rule->dst_device_count; i++) {
                unified_device_data_t target_data = *data;
                router_apply_conversion(data, &target_data, rule);
                target_data.device_id = rule->dst_device_ids[i];

                if (rule->dst_protocol_count > 0) {
                    protocol_raw_data_t raw_data;
                    conversion_result_t result = converter_unified_to_protocol(
                        router->converter, &target_data,
                        rule->dst_protocols[0], &raw_data);

                    if (result != CONVERT_SUCCESS) {
                        overall_result = result;
                    }
                }
            }
            break;

        case ROUTE_TYPE_CONDITIONAL:
            // 条件路由：根据条件决定目标
            // 这里可以实现更复杂的条件逻辑
            break;
    }

    // 应用延迟
    if (rule->delay_ms > 0) {
        router_sleep_ms(rule->delay_ms);
    }

    router_update_rule_statistics(rule, overall_result == CONVERT_SUCCESS);

    return overall_result;
}

// 检查路由条件
bool router_match_condition(const message_route_rule_t* rule,
                           const unified_device_data_t* data) {
    if (rule->condition.type == CONDITION_NONE) {
        return true;
    }

    switch (rule->condition.type) {
        case CONDITION_DEVICE_TYPE:
            return router_match_device_type(&rule->condition, data->device_type);

        case CONDITION_VALUE_RANGE:
            if (data->device_type == DEVICE_TYPE_NUMBER) {
                return router_match_value_range(&rule->condition,
                                              data->data.number_data.value);
            }
            return false;

        case CONDITION_TIME_BASED:
            return router_match_time_condition(&rule->condition);

        case CONDITION_CHANGE_STATE:
            return router_match_state_change(&rule->condition, data);

        case CONDITION_CUSTOM:
            // 这里可以实现自定义条件解析
            return true; // 暂时总是返回true

        default:
            return false;
    }
}

// 设备类型条件匹配
bool router_match_device_type(const route_condition_t* condition,
                             device_type_t device_type) {
    return condition->params.device_type_cond.device_type == device_type;
}

// 数值范围条件匹配
bool router_match_value_range(const route_condition_t* condition,
                            float value) {
    return (value >= condition->params.value_range_cond.min_value &&
            value <= condition->params.value_range_cond.max_value);
}

// 时间条件匹配
bool router_match_time_condition(const route_condition_t* condition) {
    time_t now = time(NULL);
    struct tm* tm_now = localtime(&now);

    // 检查时间段
    uint32_t current_time = (uint32_t)(tm_now->tm_hour * 3600 + tm_now->tm_min * 60 + tm_now->tm_sec);
    if (current_time < condition->params.time_cond.start_time ||
        current_time > condition->params.time_cond.end_time) {
        return false;
    }

    // 检查星期
    uint8_t today_bit = (uint8_t)(1U << tm_now->tm_wday);
    return (condition->params.time_cond.days_of_week & today_bit) != 0;
}

// 状态变化条件匹配
bool router_match_state_change(const route_condition_t* condition,
                              const unified_device_data_t* data) {
    (void)condition;
    (void)data;
    // 这里需要与之前的状态进行比较，暂时简化实现
    return true; // 暂时总是匹配
}

// 检查速率限制（按规则粒度的令牌桶实现）
// - 时间源：CLOCK_MONOTONIC，不受系统校时回拨影响
// - 速率换算：max_rate（次/分钟） -> refill_rate = max_rate / 60.0（令牌/秒）
// - 桶容量（burst）：优先使用 rate_burst，为 0 时默认等于 max_rate
// - 并发访问同一 rule 时需持有 router->queue_mutex（router_process_message 已持有）
bool router_check_rate_limit(message_route_rule_t* rule) {
    if (!rule) {
        return false;
    }
    if (rule->max_rate == 0) {
        return true; // 无限制
    }

    uint64_t now_ns = router_monotonic_ns();
    route_token_bucket_t* bucket = &rule->rate_limiter;
    double expected_rate = (double)rule->max_rate / 60.0;
    double expected_capacity = (rule->rate_burst > 0)
                                   ? (double)rule->rate_burst
                                   : (double)rule->max_rate;

    if (!bucket->initialized) {
        bucket->capacity = expected_capacity;
        bucket->tokens = expected_capacity;
        bucket->refill_rate = expected_rate;
        bucket->last_refill_ns = now_ns;
        bucket->initialized = true;
    } else {
        if (now_ns > bucket->last_refill_ns) {
            double elapsed_sec = (double)(now_ns - bucket->last_refill_ns) / 1e9;
            bucket->tokens += elapsed_sec * bucket->refill_rate;
            if (bucket->tokens > bucket->capacity) {
                bucket->tokens = bucket->capacity;
            }
            bucket->last_refill_ns = now_ns;
        } else if (now_ns < bucket->last_refill_ns) {
            bucket->last_refill_ns = now_ns;
        }

        // 若运行期修改了 max_rate 或 rate_burst，平滑同步桶配置
        if (bucket->capacity != expected_capacity || bucket->refill_rate != expected_rate) {
            bucket->capacity = expected_capacity;
            bucket->refill_rate = expected_rate;
            if (bucket->tokens > bucket->capacity) {
                bucket->tokens = bucket->capacity;
            }
        }
    }

    if (bucket->tokens >= 1.0) {
        bucket->tokens -= 1.0;
        return true;
    }

    rule->rate_limited_count++;
    return false;
}

// 应用转换参数
static void router_apply_conversion(const unified_device_data_t* src,
                                  unified_device_data_t* dst,
                                  const message_route_rule_t* rule) {
    // 复制数据
    *dst = *src;

    // 应用缩放和偏移
    if (dst->device_type == DEVICE_TYPE_NUMBER) {
        dst->data.number_data.value = dst->data.number_data.value * rule->scale_factor + rule->offset;
    }

    // 应用值映射（如果有的话）
    if (rule->value_mapping[0] != 0) {
        switch (dst->device_type) {
            case DEVICE_TYPE_SWITCH: {
                uint8_t idx = dst->data.switch_data.state ? 1U : 0U;
                dst->data.switch_data.state = rule->value_mapping[idx] != 0;
                break;
            }
            case DEVICE_TYPE_MODE:
                dst->data.mode_data.mode = (uint8_t)rule->value_mapping[dst->data.mode_data.mode];
                break;
            default:
                break;
        }
    }

    // 更新时间戳
    dst->timestamp = (uint32_t)time(NULL);
}

// 更新规则统计
static void router_update_rule_statistics(message_route_rule_t* rule, bool success) {
    if (success) {
        rule->forward_count++;
    } else {
        rule->error_count++;
    }
}

// 创建MQTT到Modbus的预设规则
conversion_result_t router_create_mqtt_to_modbus_rule(message_route_rule_t* rule,
                                                     uint32_t rule_id,
                                                     uint32_t mqtt_device_id,
                                                     uint32_t modbus_device_id) {
    if (!rule) return CONVERT_ERROR_DATA_FORMAT;

    memset(rule, 0, sizeof(message_route_rule_t));

    rule->rule_id = rule_id;
    snprintf(rule->name, sizeof(rule->name), "MQTT到Modbus转换");
    rule->type = ROUTE_TYPE_UNICAST;
    rule->priority = ROUTE_PRIORITY_NORMAL;

    rule->src_protocol = PROTOCOL_MQTT;
    rule->src_device_id = mqtt_device_id;
    rule->src_device_type = DEVICE_TYPE_MAX;

    rule->dst_protocols[0] = PROTOCOL_MODBUS;
    rule->dst_protocol_count = 1;
    rule->dst_device_ids[0] = modbus_device_id;
    rule->dst_device_count = 1;

    rule->condition.type = CONDITION_NONE;

    rule->scale_factor = 1.0f;
    rule->offset = 0.0f;

    rule->enabled = true;
    rule->bidirectional = false;
    rule->max_rate = 0; // 无限制
    rule->rate_burst = 0;
    rule->delay_ms = 0;

    return CONVERT_SUCCESS;
}

// 创建Modbus到MQTT的预设规则
conversion_result_t router_create_modbus_to_mqtt_rule(message_route_rule_t* rule,
                                                     uint32_t rule_id,
                                                     uint32_t modbus_device_id,
                                                     uint32_t mqtt_device_id) {
    if (!rule) return CONVERT_ERROR_DATA_FORMAT;

    memset(rule, 0, sizeof(message_route_rule_t));

    rule->rule_id = rule_id;
    snprintf(rule->name, sizeof(rule->name), "Modbus到MQTT转换");
    rule->type = ROUTE_TYPE_UNICAST;
    rule->priority = ROUTE_PRIORITY_NORMAL;

    rule->src_protocol = PROTOCOL_MODBUS;
    rule->src_device_id = modbus_device_id;
    rule->src_device_type = DEVICE_TYPE_MAX;

    rule->dst_protocols[0] = PROTOCOL_MQTT;
    rule->dst_protocol_count = 1;
    rule->dst_device_ids[0] = mqtt_device_id;
    rule->dst_device_count = 1;

    rule->condition.type = CONDITION_NONE;
    rule->scale_factor = 1.0f;
    rule->offset = 0.0f;
    rule->enabled = true;
    rule->bidirectional = false;
    rule->max_rate = 0;
    rule->rate_burst = 0;
    rule->delay_ms = 0;

    return CONVERT_SUCCESS;
}

// 创建广播预设规则
conversion_result_t router_create_broadcast_rule(message_route_rule_t* rule,
                                               uint32_t rule_id,
                                               protocol_type_t src_protocol,
                                               protocol_type_t dst_protocol) {
    if (!rule) return CONVERT_ERROR_DATA_FORMAT;

    memset(rule, 0, sizeof(message_route_rule_t));

    rule->rule_id = rule_id;
    snprintf(rule->name, sizeof(rule->name), "广播路由规则");
    rule->type = ROUTE_TYPE_BROADCAST;
    rule->priority = ROUTE_PRIORITY_NORMAL;

    rule->src_protocol = src_protocol;
    rule->src_device_id = 0;
    rule->src_device_type = DEVICE_TYPE_MAX;

    rule->dst_protocols[0] = dst_protocol;
    rule->dst_protocol_count = 1;

    rule->condition.type = CONDITION_NONE;
    rule->scale_factor = 1.0f;
    rule->offset = 0.0f;
    rule->enabled = true;
    rule->max_rate = 0;
    rule->rate_burst = 0;
    rule->delay_ms = 0;

    return CONVERT_SUCCESS;
}

// 获取路由器统计信息
void router_get_statistics(message_router_t* router,
                         uint32_t* total_messages,
                         uint32_t* routed_messages,
                         uint32_t* dropped_messages,
                         size_t* queue_size) {
    if (!router) return;

    pthread_mutex_lock(&router->queue_mutex);
    if (total_messages) *total_messages = router->total_messages;
    if (routed_messages) *routed_messages = router->routed_messages;
    if (dropped_messages) *dropped_messages = router->dropped_messages;
    if (queue_size) *queue_size = router->queue_size;
    pthread_mutex_unlock(&router->queue_mutex);
}

// 打印路由规则
void router_print_rules(message_router_t* router) {
    if (!router) return;

    pthread_mutex_lock(&router->queue_mutex);
    printf("[ROUTER] 路由规则列表 (共 %zu 条):\n", router->rule_count);
    for (size_t i = 0; i < router->rule_count; i++) {
        const message_route_rule_t* r = &router->rules[i];
        printf("  - ID=%u 名称=%s 启用=%d 优先级=%s(%d) 限速=%u次/分 突发=%u 匹配=%u 转发=%u 限流=%u\n",
               r->rule_id, r->name, r->enabled ? 1 : 0,
               route_priority_to_string(r->priority), (int)r->priority,
               r->max_rate, r->rate_burst > 0 ? r->rate_burst : r->max_rate,
               r->match_count, r->forward_count, r->rate_limited_count);
    }
    pthread_mutex_unlock(&router->queue_mutex);
}

// 打印队列状态
void router_print_queue_status(message_router_t* router) {
    if (!router) return;

    pthread_mutex_lock(&router->queue_mutex);
    printf("[ROUTER] 优先级队列状态: 当前=%zu, 上限=%zu, 堆容量=%zu, 溢出=%u, 限流拒绝=%u\n",
           router->queue_size, router->max_queue_size, router->heap_capacity,
           router->queue_overflows, router->rate_limited_messages);
    pthread_mutex_unlock(&router->queue_mutex);
}

// 工具函数
const char* route_type_to_string(route_type_t type) {
    switch (type) {
        case ROUTE_TYPE_UNICAST: return "单播";
        case ROUTE_TYPE_MULTICAST: return "多播";
        case ROUTE_TYPE_BROADCAST: return "广播";
        case ROUTE_TYPE_CONDITIONAL: return "条件路由";
        default: return "未知";
    }
}

const char* route_priority_to_string(route_priority_t priority) {
    switch (priority) {
        case ROUTE_PRIORITY_LOW: return "低";
        case ROUTE_PRIORITY_NORMAL: return "正常";
        case ROUTE_PRIORITY_HIGH: return "高";
        case ROUTE_PRIORITY_CRITICAL: return "关键";
        default: return "未知";
    }
}

const char* condition_type_to_string(condition_type_t type) {
    switch (type) {
        case CONDITION_NONE: return "无条件";
        case CONDITION_DEVICE_TYPE: return "设备类型";
        case CONDITION_VALUE_RANGE: return "数值范围";
        case CONDITION_TIME_BASED: return "时间条件";
        case CONDITION_CHANGE_STATE: return "状态变化";
        case CONDITION_CUSTOM: return "自定义";
        default: return "未知";
    }
}
