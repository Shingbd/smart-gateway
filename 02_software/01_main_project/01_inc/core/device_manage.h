//
// 设备管理模块 - v1.1
// 提供智能家居设备的统一管理接口
//

#ifndef HOME_GATWAY_DEVICE_MANAGE_H
#define HOME_GATWAY_DEVICE_MANAGE_H

#include <stdint.h>
#include <stdbool.h>
#include "list.h"

// 设备类型枚举
typedef enum {
    DEVICE_TYPE_SWITCH = 0,  // 开关类设备
    DEVICE_TYPE_NUMBER,       // 数值类设备
    DEVICE_TYPE_MODE,         // 模式切换设备
    DEVICE_TYPE_SENSOR,       // 传感器设备
    DEVICE_TYPE_MAX
} device_type_t;

// 设备状态枚举
typedef enum {
    DEVICE_STATE_OFFLINE = 0, // 离线
    DEVICE_STATE_ONLINE,      // 在线
    DEVICE_STATE_ERROR,       // 错误状态
    DEVICE_STATE_MAINTENANCE  // 维护状态
} device_state_t;

// 错误码定义
typedef enum {
    DEVICE_OK = 0,             // 成功
    DEVICE_ERROR_NULL_PTR,     // 空指针错误
    DEVICE_ERROR_NOT_FOUND,    // 设备未找到
    DEVICE_ERROR_INVALID_PARAM,// 参数错误
    DEVICE_ERROR_MEMORY,       // 内存错误
    DEVICE_ERROR_DUPLICATE,    // 设备重复
    DEVICE_ERROR_MAX
} device_error_t;

typedef struct {
    bool state;        // 开关状态
    uint8_t brightness; // 亮度(0-100)
} switch_data_t;

typedef struct {
    float value;       // 数值
    float min;         // 最小值
    float max;         // 最大值
    char unit[8];      // 单位
} number_data_t;


typedef struct {
    uint8_t mode;      // 当前模式
    uint8_t max_modes; // 支持的模式数
} mode_data_t;


// 设备信息结构体
typedef struct {
    uint32_t id;               // 设备唯一ID
    char name[32];             // 设备名称
    char label[16];            // 设备标签
    device_type_t type;        // 设备类型
    uint8_t group;             // 设备分组
    device_state_t state;      // 设备状态
    uint32_t timestamp;        // 最后更新时间

    // 设备参数联合体
    union {
        struct {
            bool state;        // 开关状态
            uint8_t brightness; // 亮度(0-100)
        } switch_data_t;

        struct {
            float value;       // 数值
            float min;         // 最小值
            float max;         // 最大值
            char unit[8];      // 单位
        } number_data_t;

        struct {
            uint8_t mode;      // 当前模式
            uint8_t max_modes; // 支持的模式数
        } mode_data_t;

    } params;
} device_info_t;

// 设备日志结构体
typedef struct {
    uint32_t device_id;        // 设备ID
    uint32_t timestamp;        // 时间戳
    device_state_t state;      // 状态变化
    char message[64];          // 日志信息
} device_log_t;

// 设备管理器结构体
typedef struct {
    list_t *device_list;       // 设备列表
    list_t *log_list;          // 日志列表
    uint32_t next_device_id;   // 下一个设备ID
    uint8_t log_max_count;     // 最大日志数量
} device_manager_t;

// 设备管理接口函数声明

// 初始化设备管理器
device_error_t device_manager_init(device_manager_t *manager, uint8_t max_log_count);

// 销毁设备管理器
void device_manager_destroy(device_manager_t *manager);

// 添加设备
device_error_t device_manager_add(device_manager_t *manager, const device_info_t *device);

// 删除设备
device_error_t device_manager_remove(device_manager_t *manager, uint32_t device_id);

// 查找设备
device_error_t device_manager_find(device_manager_t *manager, uint32_t device_id, device_info_t **device);

// 更新设备信息
device_error_t device_manager_update(device_manager_t *manager, uint32_t device_id, const device_info_t *new_info);

// 控制设备
device_error_t device_manager_control(device_manager_t *manager, uint32_t device_id,
                                      device_type_t type, const void *control_data);

// 获取设备状态
device_error_t device_manager_get_state(device_manager_t *manager, uint32_t device_id, device_state_t *state);

// 获取分组设备列表
device_error_t device_manager_get_group_list(device_manager_t *manager, uint8_t group,
                                             device_info_t **devices, uint32_t *count);

// 获取所有设备列表
device_error_t device_manager_get_all_list(device_manager_t *manager,
                                           device_info_t **devices, uint32_t *count);

// 添加设备日志
device_error_t device_manager_add_log(device_manager_t *manager, uint32_t device_id,
                                      const char *message);

// 获取设备日志
device_error_t device_manager_get_logs(device_manager_t *manager, uint32_t device_id,
                                       device_log_t **logs, uint32_t *count);

// 设备状态检查
device_error_t device_manager_check_device(device_manager_t *manager, uint32_t device_id);

// 批量状态检查
device_error_t device_manager_check_all(device_manager_t *manager);

#endif //HOME_GATWAY_DEVICE_MANAGE_H
