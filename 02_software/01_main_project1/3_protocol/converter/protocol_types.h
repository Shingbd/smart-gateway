#ifndef PROTOCOL_TYPES_H
#define PROTOCOL_TYPES_H

#include <stdint.h>
#include <stdbool.h>
#include "../../1_core/device/device_manage.h"

#ifdef __cplusplus
extern "C" {
#endif

// 协议类型枚举
typedef enum {
    PROTOCOL_MQTT = 0,
    PROTOCOL_ZIGBEE,
    PROTOCOL_MODBUS,
    PROTOCOL_HTTP,
    PROTOCOL_BLUETOOTH,
    PROTOCOL_MAX
} protocol_type_t;

// 数据方向枚举
typedef enum {
    DATA_DIR_INGRESS = 0,  // 数据进入网关（从设备到网关）
    DATA_DIR_EGRESS        // 数据离开网关（从网关到设备）
} data_direction_t;

// 数据质量等级
typedef enum {
    DATA_QUALITY_GOOD = 0,
    DATA_QUALITY_UNCERTAIN,
    DATA_QUALITY_BAD
} data_quality_t;

// 统一设备数据结构 - 这是协议转换的核心
typedef struct {
    // 设备标识
    uint32_t device_id;           // 统一设备ID
    char device_name[32];         // 设备名称
    char device_location[16];     // 设备位置
    device_type_t device_type;    // 设备类型

    // 协议信息
    protocol_type_t src_protocol; // 源协议类型
    char src_address[64];         // 源协议地址（MQTT主题、Modbus地址等）

    // 数据内容
    union {
        // 开关类设备（灯光、风扇等）
        struct {
            bool state;           // 开关状态
            bool dimmable;        // 是否可调光
            uint8_t brightness;   // 亮度 (0-100)
        } switch_data;

        // 数值类设备（温度、湿度等）
        struct {
            float value;          // 数值
            float min_value;      // 最小值
            float max_value;      // 最大值
            char unit[8];         // 单位
        } number_data;

        // 模式类设备（空调模式等）
        struct {
            uint8_t mode;         // 当前模式
            uint8_t mode_count;   // 模式总数
            char modes[8][16];    // 模式名称列表
        } mode_data;

        // 传感器类设备（复合传感器）
        struct {
            float temperature;    // 温度
            float humidity;       // 湿度
            float pressure;       // 气压
            uint32_t luminosity;  // 光照强度
            bool motion;          // 运动检测
        } sensor_data;
    } data;

    // 元数据
    uint32_t timestamp;           // 时间戳 (Unix时间戳，秒)
    data_quality_t quality;       // 数据质量
    data_direction_t direction;   // 数据方向
    bool writable;                // 是否可写
} unified_device_data_t;

// 协议原始数据结构
typedef struct {
    protocol_type_t protocol;     // 协议类型
    char device_address[64];      // 设备地址
    void* raw_data;              // 原始数据指针
    size_t data_size;            // 数据大小
    uint32_t timestamp;          // 时间戳
} protocol_raw_data_t;

// 设备映射关系
typedef struct {
    uint32_t unified_device_id;   // 统一设备ID
    protocol_type_t protocol;     // 协议类型
    char protocol_address[64];    // 协议特定地址
    bool is_primary;              // 是否为主协议
    bool enabled;                 // 是否启用
} device_mapping_t;

// 转换规则
typedef struct {
    uint32_t rule_id;             // 规则ID
    protocol_type_t src_protocol; // 源协议
    protocol_type_t dst_protocol; // 目标协议
    uint32_t src_device_id;       // 源设备ID
    uint32_t dst_device_id;       // 目标设备ID

    // 转换参数
    float scale_factor;           // 缩放因子
    float offset;                 // 偏移量
    uint8_t bit_position;         // 位位置（用于位操作）
    uint8_t bit_length;           // 位长度
    char value_mapping[256];      // 值映射表

    bool enabled;                 // 是否启用
    bool bidirectional;           // 是否双向转换
    uint32_t update_interval;     // 更新间隔（秒）
} conversion_rule_t;

// 转换结果
typedef enum {
    CONVERT_SUCCESS = 0,
    CONVERT_ERROR_PROTOCOL_NOT_SUPPORTED,
    CONVERT_ERROR_DEVICE_NOT_FOUND,
    CONVERT_ERROR_DATA_FORMAT,
    CONVERT_ERROR_CONVERSION_FAILED,
    CONVERT_ERROR_BUFFER_OVERFLOW,
    CONVERT_ERROR_PERMISSION_DENIED,
    CONVERT_ERROR_TIMEOUT
} conversion_result_t;

// 协议转换器状态
typedef struct {
    uint32_t total_conversions;       // 总转换次数
    uint32_t successful_conversions;  // 成功转换次数
    uint32_t failed_conversions;      // 失败转换次数
    uint32_t last_conversion_time;    // 最后转换时间
    uint32_t start_time;             // 启动时间
} converter_stats_t;

#ifdef __cplusplus
}
#endif

#endif // PROTOCOL_TYPES_H