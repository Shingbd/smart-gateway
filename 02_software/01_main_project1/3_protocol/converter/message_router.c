#include "message_router.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>

// 内部函数声明
static void router_apply_conversion(const unified_device_data_t* src,
                                  unified_device_data_t* dst,
                                  const message_route_rule_t* rule);

static void router_update_rule_statistics(message_route_rule_t* rule, bool success);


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
    r->max_queue_size = 1000; // 默认最大队列大小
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
    if (router->running) {
        router->running = false;
        pthread_cond_signal(&router->queue_cond);
        pthread_join(router->worker_thread, NULL);
    }

    // 清理队列
    router_clear_queue(router);

    // 释放规则
    if (router->rules) {
        free(router->rules);
    }

    // 销毁同步对象
    pthread_mutex_destroy(&router->queue_mutex);
    pthread_cond_destroy(&router->queue_cond);

    free(router);
    printf("[ROUTER] 消息路由器已销毁\n");
}

// 启动路由器
conversion_result_t router_start(message_router_t* router) {
    if (!router || router->running) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    router->running = true;

    // 创建工作线程
    if (pthread_create(&router->worker_thread, NULL, router_worker_thread, router) != 0) {
        router->running = false;
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    printf("[ROUTER] 消息路由器启动成功\n");
    return CONVERT_SUCCESS;
}

// 停止路由器
void router_stop(message_router_t* router) {
    if (!router || !router->running) return;

    router->running = false;

    // 唤醒工作线程
    pthread_cond_signal(&router->queue_cond);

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
    message_route_rule_t* new_rules = realloc(router->rules,
                                             (router->rule_count + 1) * sizeof(message_route_rule_t));
    if (!new_rules) {
        pthread_mutex_unlock(&router->queue_mutex);
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    router->rules = new_rules;
    router->rules[router->rule_count] = *rule;
    router->rule_count++;

    pthread_mutex_unlock(&router->queue_mutex);

    printf("[ROUTER] 添加路由规则: ID=%u, 类型=%s, 优先级=%s\n",
           rule->rule_id,
           route_type_to_string(rule->type),
           route_priority_to_string(rule->priority));
    return CONVERT_SUCCESS;
}

// 处理消息
conversion_result_t router_process_message(message_router_t* router,
                                         const unified_device_data_t* data) {
    if (!router || !data) {
        return CONVERT_ERROR_DATA_FORMAT;
    }

    bool routed = false;

    pthread_mutex_lock(&router->queue_mutex);
    router->total_messages++;

    // 查找匹配的规则（按优先级排序）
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

        // 检查速率限制
        if (!router_check_rate_limit(rule)) {
            printf("[ROUTER] 规则%u速率限制，跳过消息\n", rule->rule_id);
            continue;
        }

        // 更新规则统计
        rule->match_count++;
        rule->last_match_time = time(NULL);

        // 将消息加入队列
        conversion_result_t result = router_enqueue_message(router, data, rule);
        if (result == CONVERT_SUCCESS) {
            routed = true;
            rule->forward_count++;
        } else {
            rule->error_count++;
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

    return routed ? CONVERT_SUCCESS : CONVERT_ERROR_DEVICE_NOT_FOUND;
}

// 消息入队
conversion_result_t router_enqueue_message(message_router_t* router,
                                         const unified_device_data_t* data,
                                         message_route_rule_t* rule) {
    // 检查队列大小
    if (router->queue_size >= router->max_queue_size) {
        router->queue_overflows++;
        printf("[ROUTER] 队列已满，丢弃消息\n");
        return CONVERT_ERROR_BUFFER_OVERFLOW;
    }

    // 创建队列项
    message_queue_item_t* item = malloc(sizeof(message_queue_item_t));
    if (!item) {
        return CONVERT_ERROR_CONVERSION_FAILED;
    }

    memcpy(&item->data, data, sizeof(unified_device_data_t));
    item->rule = rule;
    item->timestamp = time(NULL);
    item->retry_count = 0;
    item->next = NULL;

    // 加入队列
    if (router->queue_tail) {
        router->queue_tail->next = item;
    } else {
        router->queue_head = item;
    }
    router->queue_tail = item;
    router->queue_size++;

    return CONVERT_SUCCESS;
}

// 消息出队
message_queue_item_t* router_dequeue_message(message_router_t* router) {
    if (!router || !router->queue_head) {
        return NULL;
    }

    message_queue_item_t* item = router->queue_head;
    router->queue_head = item->next;

    if (router->queue_head == NULL) {
        router->queue_tail = NULL;
    }

    router->queue_size--;
    return item;
}

// 清空队列
void router_clear_queue(message_router_t* router) {
    if (!router) return;

    pthread_mutex_lock(&router->queue_mutex);

    message_queue_item_t* item = router->queue_head;
    while (item) {
        message_queue_item_t* next = item->next;
        free(item);
        item = next;
    }

    router->queue_head = NULL;
    router->queue_tail = NULL;
    router->queue_size = 0;

    pthread_mutex_unlock(&router->queue_mutex);
}

// 工作线程
void* router_worker_thread(void* arg) {
    message_router_t* router = (message_router_t*)arg;
    if (!router) return NULL;

    printf("[ROUTER] 工作线程启动\n");

    while (router->running) {
        pthread_mutex_lock(&router->queue_mutex);

        // 等待队列中有消息
        while (!router->queue_head && router->running) {
            pthread_cond_wait(&router->queue_cond, &router->queue_mutex);
        }

        if (!router->running) {
            pthread_mutex_unlock(&router->queue_mutex);
            break;
        }

        // 处理队列中的消息
        message_queue_item_t* item = router_dequeue_message(router);
        pthread_mutex_unlock(&router->queue_mutex);

        if (item) {
            // 路由消息
            conversion_result_t result = router_route_message(router, &item->data, item->rule);

            if (result == CONVERT_SUCCESS) {
                router->routed_messages++;
            }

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
        usleep(rule->delay_ms * 1000);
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
    uint32_t current_time = tm_now->tm_hour * 3600 + tm_now->tm_min * 60 + tm_now->tm_sec;
    if (current_time < condition->params.time_cond.start_time ||
        current_time > condition->params.time_cond.end_time) {
        return false;
    }

    // 检查星期
    uint8_t today_bit = 1 << tm_now->tm_wday;
    return (condition->params.time_cond.days_of_week & today_bit) != 0;
}

// 状态变化条件匹配
bool router_match_state_change(const route_condition_t* condition,
                              const unified_device_data_t* data) {
    // 这里需要与之前的状态进行比较，暂时简化实现
    return true; // 暂时总是匹配
}

// 检查速率限制
bool router_check_rate_limit(const message_route_rule_t* rule) {
    if (rule->max_rate == 0) {
        return true; // 无限制
    }

    uint32_t now = time(NULL);
    uint32_t window_start = now - 60; // 1分钟窗口

    // 简化实现：只检查最近一次转发时间
    if (rule->last_match_time >= window_start) {
        // 这里应该实现更精确的速率限制
        return true; // 暂时允许
    }

    return true;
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
            case DEVICE_TYPE_SWITCH:
                if (dst->data.switch_data.state < 256) {
                    dst->data.switch_data.state = rule->value_mapping[dst->data.switch_data.state] != 0;
                }
                break;
            case DEVICE_TYPE_MODE:
                if (dst->data.mode_data.mode < 256) {
                    dst->data.mode_data.mode = rule->value_mapping[dst->data.mode_data.mode];
                }
                break;
            default:
                break;
        }
    }

    // 更新时间戳
    dst->timestamp = time(NULL);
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
    rule->delay_ms = 0;

    return CONVERT_SUCCESS;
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