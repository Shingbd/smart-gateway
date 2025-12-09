#ifndef MODBUS_ADAPTER_H
#define MODBUS_ADAPTER_H

#include "unified_converter.h"
#include "../modbus/modbus_client.h"
#include "protocol_types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Modbus寄存器类型
typedef enum {
    MODBUS_COIL = 0,          // 线圈 (1-bit, 读写)
    MODBUS_DISCRETE,          // 离散输入 (1-bit, 只读)
    MODBUS_HOLDING_REGISTER,  // 保持寄存器 (16-bit, 读写)
    MODBUS_INPUT_REGISTER     // 输入寄存器 (16-bit, 只读)
} modbus_register_type_t;

// Modbus设备配置
typedef struct {
    uint32_t device_id;              // 统一设备ID
    uint8_t slave_id;                // Modbus从站ID
    modbus_register_type_t reg_type; // 寄存器类型
    uint16_t start_address;          // 起始地址
    uint16_t register_count;         // 寄存器数量
    device_type_t device_type;       // 设备类型
    float scale_factor;              // 缩放因子
    float offset;                    // 偏移量
    int poll_interval;               // 轮询间隔（秒）
    bool enabled;                    // 是否启用
} modbus_device_config_t;

// Modbus数据点定义
typedef struct {
    uint16_t address;                // 寄存器地址
    modbus_register_type_t type;     // 寄存器类型
    char name[32];                   // 数据点名称
    // data_type_t data_type;           // 数据类型
    float scale;                     // 缩放因子
    float offset;                    // 偏移量
    int8_t bit_position;             // 位位置（用于位操作）
    int8_t bit_length;               // 位长度
} modbus_datapoint_t;

// Modbus适配器上下文
typedef struct {
    modbus_t* modbus_ctx;            // Modbus上下文
    protocol_converter_t* converter; // 协议转换器
    modbus_device_config_t* device_configs; // 设备配置
    size_t config_count;             // 配置数量
    pthread_mutex_t mutex;           // 互斥锁
    bool initialized;                // 初始化标志
    bool connected;                  // 连接状态
    char serial_device[32];          // 串口设备路径
    int baud_rate;                   // 波特率
    char parity;                     // 校验位
    int data_bits;                   // 数据位
    int stop_bits;                   // 停止位
} modbus_adapter_context_t;

// Modbus适配器生命周期
conversion_result_t modbus_adapter_init(modbus_adapter_context_t* ctx,
                                       protocol_converter_t* converter,
                                       const char* serial_device,
                                       int baud_rate,
                                       char parity,
                                       int data_bits,
                                       int stop_bits);

void modbus_adapter_cleanup(modbus_adapter_context_t* ctx);

// 连接管理
conversion_result_t modbus_adapter_connect(modbus_adapter_context_t* ctx);
void modbus_adapter_disconnect(modbus_adapter_context_t* ctx);
bool modbus_adapter_is_connected(modbus_adapter_context_t* ctx);

// 设备配置管理
conversion_result_t modbus_adapter_add_device(modbus_adapter_context_t* ctx,
                                             uint32_t device_id,
                                             uint8_t slave_id,
                                             modbus_register_type_t reg_type,
                                             uint16_t start_address,
                                             uint16_t register_count,
                                             device_type_t device_type,
                                             float scale_factor,
                                             float offset,
                                             int poll_interval);

conversion_result_t modbus_adapter_remove_device(modbus_adapter_context_t* ctx,
                                                uint32_t device_id);

// 协议转换函数
conversion_result_t modbus_to_unified(const protocol_raw_data_t* raw_data,
                                     unified_device_data_t* unified_data);

conversion_result_t unified_to_modbus(const unified_device_data_t* unified_data,
                                     protocol_raw_data_t* raw_data);

// 数据读写操作
conversion_result_t modbus_adapter_read_device(modbus_adapter_context_t* ctx,
                                              uint32_t device_id,
                                              unified_device_data_t* data);

conversion_result_t modbus_adapter_write_device(modbus_adapter_context_t* ctx,
                                               uint32_t device_id,
                                               const unified_device_data_t* data);

// 批量操作
conversion_result_t modbus_adapter_poll_all_devices(modbus_adapter_context_t* ctx);

// 轮询线程
void* modbus_adapter_poll_thread(void* arg);

// 工具函数
const char* modbus_register_type_to_string(modbus_register_type_t type);
conversion_result_t modbus_address_to_string(uint16_t address, modbus_register_type_t type,
                                           char* str, size_t str_size);

conversion_result_t parse_modbus_registers(const uint16_t* registers, uint16_t count,
                                         modbus_datapoint_t* datapoints, size_t dp_count,
                                         unified_device_data_t* data);

conversion_result_t build_modbus_registers(const unified_device_data_t* data,
                                         modbus_datapoint_t* datapoints, size_t dp_count,
                                         uint16_t* registers, uint16_t* count);

// 数据类型转换
conversion_result_t convert_to_float(const uint16_t* registers, size_t count,
                                   float scale, float offset, float* result);

conversion_result_t convert_from_float(float value, float scale, float offset,
                                     uint16_t* registers, size_t* count);

conversion_result_t convert_to_bool(const uint8_t* bits, size_t bit_count,
                                  int8_t bit_pos, bool* result);

conversion_result_t convert_from_bool(bool value, int8_t bit_pos, int8_t bit_length,
                                    uint8_t* bits, size_t bit_count);

#ifdef __cplusplus
}
#endif

#endif // MODBUS_ADAPTER_H