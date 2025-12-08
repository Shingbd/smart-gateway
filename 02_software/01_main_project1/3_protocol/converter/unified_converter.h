#ifndef UNIFIED_CONVERTER_H
#define UNIFIED_CONVERTER_H

#include "protocol_types.h"
#include <pthread.h>

#ifdef __cplusplus
extern "C" {
#endif

// 协议转换器结构
typedef struct protocol_converter protocol_converter_t;

// 协议转换回调函数类型
typedef conversion_result_t (*protocol_convert_func_t)(const protocol_raw_data_t* src,
                                                      unified_device_data_t* dst);

typedef conversion_result_t (*unified_convert_func_t)(const unified_device_data_t* src,
                                                      protocol_raw_data_t* dst);

// 数据变化事件回调
typedef void (*data_change_callback_t)(const unified_device_data_t* data,
                                      protocol_type_t src_protocol,
                                      void* user_data);

// 协议转换器接口
struct protocol_converter {
    // 配置
    device_mapping_t* device_mappings;     // 设备映射表
    size_t mapping_count;                  // 映射数量
    conversion_rule_t* conversion_rules;   // 转换规则
    size_t rule_count;                     // 规则数量

    // 协议适配器
    protocol_convert_func_t to_unified[PROTOCOL_MAX];      // 各协议转统一格式
    unified_convert_func_t from_unified[PROTOCOL_MAX];    // 统一格式转各协议

    // 事件处理
    data_change_callback_t change_callback;    // 数据变化回调
    void* callback_user_data;                  // 回调用户数据

    // 统计信息
    converter_stats_t stats;                   // 转换统计

    // 同步
    pthread_mutex_t mutex;                     // 互斥锁

    // 状态
    bool initialized;                          // 是否已初始化
};

// 协议转换器生命周期管理
conversion_result_t protocol_converter_create(protocol_converter_t** converter);
void protocol_converter_destroy(protocol_converter_t* converter);

// 设备映射管理
conversion_result_t converter_add_device_mapping(protocol_converter_t* converter,
                                                uint32_t unified_id,
                                                protocol_type_t protocol,
                                                const char* protocol_address,
                                                bool is_primary);

conversion_result_t converter_remove_device_mapping(protocol_converter_t* converter,
                                                   uint32_t unified_id,
                                                   protocol_type_t protocol);

conversion_result_t converter_find_device_mapping(protocol_converter_t* converter,
                                                 const char* protocol_address,
                                                 protocol_type_t protocol,
                                                 device_mapping_t* mapping);

// 转换规则管理
conversion_result_t converter_add_conversion_rule(protocol_converter_t* converter,
                                                 const conversion_rule_t* rule);

conversion_result_t converter_remove_conversion_rule(protocol_converter_t* converter,
                                                    uint32_t rule_id);

conversion_result_t converter_find_conversion_rules(protocol_converter_t* converter,
                                                   uint32_t src_device_id,
                                                   protocol_type_t dst_protocol,
                                                   conversion_rule_t** rules,
                                                   size_t* rule_count);

// 核心转换功能
conversion_result_t converter_protocol_to_unified(protocol_converter_t* converter,
                                                 const protocol_raw_data_t* raw_data,
                                                 unified_device_data_t* unified_data);

conversion_result_t converter_unified_to_protocol(protocol_converter_t* converter,
                                                 const unified_device_data_t* unified_data,
                                                 protocol_type_t target_protocol,
                                                 protocol_raw_data_t* raw_data);

conversion_result_t converter_auto_route(protocol_converter_t* converter,
                                        const unified_device_data_t* data);

// 事件处理
void converter_set_change_callback(protocol_converter_t* converter,
                                  data_change_callback_t callback,
                                  void* user_data);

// 统计和调试
void converter_get_stats(protocol_converter_t* converter, converter_stats_t* stats);
void converter_reset_stats(protocol_converter_t* converter);

// 工具函数
const char* protocol_type_to_string(protocol_type_t protocol);
const char* conversion_result_to_string(conversion_result_t result);
const char* data_quality_to_string(data_quality_t quality);

// 数据验证
bool converter_validate_unified_data(const unified_device_data_t* data);
bool converter_validate_address(const char* address, protocol_type_t protocol);

#ifdef __cplusplus
}
#endif

#endif // UNIFIED_CONVERTER_H