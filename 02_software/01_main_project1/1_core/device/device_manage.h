//
// 设备管理模块 - v1.1
// 提供智能家居设备的统一管理接口
//

#ifndef HOME_GATWAY_DEVICE_MANAGE_H
#define HOME_GATWAY_DEVICE_MANAGE_H

#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>
#include "list.h"

#define DEVICE_UNIQUE_ID_MAX_LEN   64
#define DEVICE_TOPIC_MAX_LEN       64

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
    char unique_id[DEVICE_UNIQUE_ID_MAX_LEN];   // 外部发现唯一标识（如 HA MQTT Discovery unique_id）
    char state_topic[DEVICE_TOPIC_MAX_LEN];     // 状态主题（可选，MQTT stat_t）
    char command_topic[DEVICE_TOPIC_MAX_LEN];   // 控制主题（可选，MQTT cmd_t）

    // 设备参数联合体
    union {
        switch_data_t switch_data;
        number_data_t number_data;
        mode_data_t mode_data;
    } params;
} device_info_t;

// 设备管理器结构体
typedef struct {
    list_t *device_list;       // 设备列表
    uint32_t next_device_id;   // 下一个设备ID
    pthread_mutex_t lock;      // 设备表互斥锁（与现网协议层风格一致，保护并发查询与发现注册）
} device_manager_t;

// 设备管理接口函数声明

// 初始化设备管理器
device_error_t device_manager_init(device_manager_t *manager);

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


// 获取设备日志 - 已弃用，使用utils日志系统
device_error_t device_manager_get_logs(device_manager_t *manager, uint32_t device_id,
                                       void **logs, uint32_t *count);

// 设备状态检查
device_error_t device_manager_check_device(device_manager_t *manager, uint32_t device_id);

// 批量状态检查
device_error_t device_manager_check_all(device_manager_t *manager);

// 发现设备幂等注册/更新：同 unique_id（或同非零 id）原地更新元数据与在线状态，不重复建节点
device_error_t device_manager_upsert_discovered(device_manager_t *manager,
                                                const device_info_t *device,
                                                uint32_t *out_device_id,
                                                bool *out_created);

// 按 unique_id 查找设备（线程安全，拷贝快照到 out_device）
device_error_t device_manager_find_by_unique_id(device_manager_t *manager,
                                                const char *unique_id,
                                                device_info_t *out_device);

// 按 unique_id 显式更新设备状态（如 LWT 或 HA 空 config 清除）
device_error_t device_manager_set_state_by_unique_id(device_manager_t *manager,
                                                     const char *unique_id,
                                                     device_state_t state);

// 获取当前设备总数
device_error_t device_manager_count(device_manager_t *manager, uint32_t *count);

#endif //HOME_GATWAY_DEVICE_MANAGE_H
