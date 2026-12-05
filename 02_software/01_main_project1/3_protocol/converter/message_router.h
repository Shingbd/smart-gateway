#ifndef MESSAGE_ROUTER_H
#define MESSAGE_ROUTER_H

#include "unified_converter.h"
#include <pthread.h>

#ifdef __cplusplus
extern "C" {
#endif

// 消息路由优先级
typedef enum {
    ROUTE_PRIORITY_LOW = 0,
    ROUTE_PRIORITY_NORMAL,
    ROUTE_PRIORITY_HIGH,
    ROUTE_PRIORITY_CRITICAL
} route_priority_t;

// 路由规则类型
typedef enum {
    ROUTE_TYPE_UNICAST = 0,    // 单播：一对一
    ROUTE_TYPE_MULTICAST,      // 多播：一对多
    ROUTE_TYPE_BROADCAST,      // 广播：一对所有
    ROUTE_TYPE_CONDITIONAL     // 条件路由：根据条件路由
} route_type_t;

// 路由条件类型
typedef enum {
    CONDITION_NONE = 0,        // 无条件
    CONDITION_DEVICE_TYPE,     // 设备类型条件
    CONDITION_VALUE_RANGE,     // 数值范围条件
    CONDITION_TIME_BASED,      // 时间条件
    CONDITION_CHANGE_STATE,    // 状态变化条件
    CONDITION_CUSTOM           // 自定义条件
} condition_type_t;

// 路由条件结构
typedef struct {
    condition_type_t type;     // 条件类型
    union {
        struct {
            device_type_t device_type;
        } device_type_cond;

        struct {
            float min_value;
            float max_value;
        } value_range_cond;

        struct {
            uint32_t start_time;  // 开始时间（秒）
            uint32_t end_time;    // 结束时间（秒）
            uint8_t days_of_week; // 星期掩码（bit0=星期日）
        } time_cond;

        struct {
            bool from_offline;
            bool to_online;
            bool error_state;
        } state_change_cond;

        struct {
            char expression[128]; // 自定义表达式
        } custom_cond;
    } params;
} route_condition_t;

// 令牌桶限流器状态（按路由规则独立维护）
typedef struct {
    double tokens;                  // 当前可用令牌数
    double capacity;                // 桶容量（最大突发量 burst）
    double refill_rate;             // 令牌补给速率（令牌/秒，由 max_rate / 60.0 换算）
    uint64_t last_refill_ns;        // 上次补给的单调时钟时间戳（CLOCK_MONOTONIC，纳秒）
    bool initialized;               // 是否已初始化
} route_token_bucket_t;

// 消息路由规则
typedef struct {
    uint32_t rule_id;               // 规则ID
    char name[64];                  // 规则名称
    route_type_t type;              // 路由类型
    route_priority_t priority;      // 优先级（数值越大越高：CRITICAL > HIGH > NORMAL > LOW）

    // 源条件
    protocol_type_t src_protocol;   // 源协议类型
    uint32_t src_device_id;         // 源设备ID（0表示任意设备）
    device_type_t src_device_type;  // 源设备类型

    // 目标条件
    protocol_type_t dst_protocols[PROTOCOL_MAX]; // 目标协议数组
    size_t dst_protocol_count;      // 目标协议数量
    uint32_t dst_device_ids[16];    // 目标设备ID数组
    size_t dst_device_count;        // 目标设备数量

    // 路由条件
    route_condition_t condition;    // 路由条件

    // 转换参数
    float scale_factor;             // 缩放因子
    float offset;                   // 偏移量
    char value_mapping[256];        // 值映射表

    // 控制参数
    bool enabled;                   // 是否启用
    bool bidirectional;             // 是否双向
    uint32_t max_rate;              // 最大速率（次/分钟，0=无限制）
    uint32_t rate_burst;            // 令牌桶突发容量（0=默认等于max_rate）
    uint32_t delay_ms;              // 延迟时间（毫秒）

    // 令牌桶运行态（内部维护，由 router->queue_mutex 保护）
    route_token_bucket_t rate_limiter;

    // 统计信息
    uint32_t match_count;           // 匹配次数
    uint32_t forward_count;         // 转发次数
    uint32_t error_count;           // 错误次数
    uint32_t rate_limited_count;    // 触发限流拒绝次数
    uint32_t last_match_time;       // 最后匹配时间
} message_route_rule_t;

// 消息队列项
typedef struct message_queue_item {
    unified_device_data_t data;     // 统一设备数据
    message_route_rule_t* rule;     // 匹配的规则
    uint32_t rule_id;               // 匹配的规则ID快照
    route_priority_t priority;      // 入队优先级快照（数值越大越高）
    uint64_t seq;                   // 单调递增入队序号（同优先级保持 FIFO）
    uint32_t timestamp;             // 时间戳
    uint32_t retry_count;           // 重试次数
} message_queue_item_t;

// 消息路由器上下文
typedef struct {
    protocol_converter_t* converter; // 协议转换器
    message_route_rule_t* rules;     // 路由规则
    size_t rule_count;               // 规则数量

    // 优先级消息队列（二叉大顶堆：priority 降序，同优先级 seq 升序 FIFO）
    message_queue_item_t** heap;     // 二叉堆数组（0-based）
    size_t heap_capacity;            // 堆数组已分配容量
    size_t queue_size;               // 当前队列大小
    size_t max_queue_size;           // 最大队列大小（满则拒绝入队）
    uint64_t next_seq;               // 单调递增入队序号

    // 线程和同步
    pthread_t worker_thread;         // 工作线程
    pthread_mutex_t queue_mutex;     // 队列与规则互斥锁
    pthread_cond_t queue_cond;       // 队列条件变量
    volatile bool running;           // 运行标志

    // 统计信息
    uint32_t total_messages;         // 总消息数
    uint32_t routed_messages;        // 已路由消息数
    uint32_t dropped_messages;       // 丢弃消息数
    uint32_t queue_overflows;        // 队列溢出次数
    uint32_t rate_limited_messages;  // 限流拒绝总次数
} message_router_t;

// 消息路由器生命周期
conversion_result_t message_router_create(message_router_t** router,
                                         protocol_converter_t* converter);

void message_router_destroy(message_router_t* router);

conversion_result_t router_start(message_router_t* router);

void router_stop(message_router_t* router);

// 路由规则管理
conversion_result_t router_add_rule(message_router_t* router,
                                  const message_route_rule_t* rule);

conversion_result_t router_remove_rule(message_router_t* router,
                                     uint32_t rule_id);

conversion_result_t router_update_rule(message_router_t* router,
                                     const message_route_rule_t* rule);

conversion_result_t router_find_rule(message_router_t* router,
                                   uint32_t rule_id,
                                   message_route_rule_t** rule);

// 路由控制
conversion_result_t router_enable_rule(message_router_t* router,
                                     uint32_t rule_id,
                                     bool enabled);

conversion_result_t router_set_rule_priority(message_router_t* router,
                                            uint32_t rule_id,
                                            route_priority_t priority);

// 消息处理
conversion_result_t router_process_message(message_router_t* router,
                                         const unified_device_data_t* data);

conversion_result_t router_route_message(message_router_t* router,
                                       const unified_device_data_t* data,
                                       message_route_rule_t* rule);

// 队列管理
conversion_result_t router_enqueue_message(message_router_t* router,
                                         const unified_device_data_t* data,
                                         message_route_rule_t* rule);

message_queue_item_t* router_dequeue_message(message_router_t* router);

void router_clear_queue(message_router_t* router);

// 工作线程
void* router_worker_thread(void* arg);

// 路由匹配
bool router_match_condition(const message_route_rule_t* rule,
                           const unified_device_data_t* data);

bool router_match_device_type(const route_condition_t* condition,
                             device_type_t device_type);

bool router_match_value_range(const route_condition_t* condition,
                            float value);

bool router_match_time_condition(const route_condition_t* condition);

bool router_match_state_change(const route_condition_t* condition,
                              const unified_device_data_t* data);

// 速率限制（令牌桶；并发调用需持有 router->queue_mutex）
bool router_check_rate_limit(message_route_rule_t* rule);

// 规则加载和保存
conversion_result_t router_load_rules_from_file(message_router_t* router,
                                              const char* filename);

conversion_result_t router_save_rules_to_file(message_router_t* router,
                                            const char* filename);

// 预定义规则创建
conversion_result_t router_create_mqtt_to_modbus_rule(message_route_rule_t* rule,
                                                     uint32_t rule_id,
                                                     uint32_t mqtt_device_id,
                                                     uint32_t modbus_device_id);

conversion_result_t router_create_modbus_to_mqtt_rule(message_route_rule_t* rule,
                                                     uint32_t rule_id,
                                                     uint32_t modbus_device_id,
                                                     uint32_t mqtt_device_id);

conversion_result_t router_create_broadcast_rule(message_route_rule_t* rule,
                                               uint32_t rule_id,
                                               protocol_type_t src_protocol,
                                               protocol_type_t dst_protocol);

// 统计和调试
void router_get_statistics(message_router_t* router,
                         uint32_t* total_messages,
                         uint32_t* routed_messages,
                         uint32_t* dropped_messages,
                         size_t* queue_size);

void router_print_rules(message_router_t* router);

void router_print_queue_status(message_router_t* router);

// 工具函数
const char* route_type_to_string(route_type_t type);
const char* route_priority_to_string(route_priority_t priority);
const char* condition_type_to_string(condition_type_t type);

#ifdef __cplusplus
}
#endif

#endif // MESSAGE_ROUTER_H