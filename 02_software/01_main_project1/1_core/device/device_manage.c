#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "device_manage.h"
#include "mqtt_platform.h"
#include "list.h"
#include "log.h"

list_node_t * device_list_find_by_id(list_t *list, uint32_t device_id){
    if(list == NULL)return NULL;
    list_node_t *current = list->head;
    while(current){
        device_info_t *deviceInfo = (device_info_t *)current->data;
        if(deviceInfo->id == device_id)return current;
        current = current->next;
    }
    return NULL;
}

// 内部函数：记录设备管理日志
static void device_manager_log(device_info_t *device, const char *action, const char *details) {
    if (device == NULL || action == NULL) return;

    const char *device_type_names[] = {"SWITCH", "NUMBER", "MODE", "SENSOR"};
    const char *device_type_name = (device->type < DEVICE_TYPE_MAX) ?
                                  device_type_names[device->type] : "UNKNOWN";

    if (details != NULL) {
        LOG_INFO("Device %s [ID:%u, Type:%s, Name:%s] - %s: %s",
                action, device->id, device_type_name, device->name, action, details);
    } else {
        LOG_INFO("Device %s [ID:%u, Type:%s, Name:%s] - %s",
                action, device->id, device_type_name, device->name, action);
    }
}

device_error_t device_manager_init(device_manager_t *manager){
    if(manager == NULL){
        return DEVICE_ERROR_NULL_PTR;
    }

    manager->device_list = list_init(sizeof(device_info_t));
    if(!manager->device_list){
        return DEVICE_ERROR_MEMORY;
    }

    manager->next_device_id = 1;

    LOG_INFO("Device manager initialized successfully");
    return DEVICE_OK;
}

void device_manager_destroy(device_manager_t *manager){
    if (!manager) return;

    LOG_INFO("Device manager shutting down...");

    if(manager->device_list){
        list_clear(manager->device_list);
        free(manager->device_list);
    }

    // log_list 不再使用，无需清理
    free(manager);

    LOG_INFO("Device manager destroyed");
}

device_error_t device_manager_add(device_manager_t *manager, const device_info_t *device){
    if(manager == NULL || device == NULL){
        return DEVICE_ERROR_NULL_PTR;
    }

    // 如果设备ID为0，自动分配一个新ID
    device_info_t new_device = *device;
    if (new_device.id == 0) {
        new_device.id = manager->next_device_id++;
    } else {
        // 检查设备是否已经存在
        if(device_list_find_by_id(manager->device_list, new_device.id) != NULL){
            return DEVICE_ERROR_DUPLICATE;
        }
    }

    // 设置时间戳
    new_device.timestamp = (uint32_t)time(NULL);

    uint8_t ret;
    list_node_t *new_node = list_node_creat(&new_device, sizeof(device_info_t));
    if(new_node == NULL) {
        return DEVICE_ERROR_MEMORY;
    }

    ret = list_tail_insert(manager->device_list, new_node);
    if(ret != 0){
        free(new_node);
        return DEVICE_ERROR_MEMORY;
    }

    // 使用utils日志系统记录设备添加
    device_manager_log(&new_device, "ADDED", "New device registered to system");

    return DEVICE_OK;
}




device_error_t device_manager_remove(device_manager_t *manager, uint32_t device_id){
    if(manager == NULL){
        return DEVICE_ERROR_NULL_PTR;
    }

    list_node_t *list_node;
    list_node = device_list_find_by_id(manager->device_list, device_id);
    if(list_node == NULL)
        return DEVICE_ERROR_NOT_FOUND;
    else{
        list_pos_del(manager->device_list, list_node);
        return DEVICE_OK;
    }
}

device_error_t device_manager_find(device_manager_t *manager, uint32_t device_id,
                                   device_info_t **device){
    if(manager == NULL || device == NULL){
        return DEVICE_ERROR_NULL_PTR;
    }
    list_node_t *list_node;
    list_node = device_list_find_by_id(manager->device_list, device_id);
    if(list_node == NULL)
        return DEVICE_ERROR_NOT_FOUND;
    else{
        *device = (device_info_t *)list_node->data;
        return DEVICE_OK;
    }
}

device_error_t device_manager_update(device_manager_t *manager, uint32_t device_id, const device_info_t *new_info) {
    if (manager == NULL || new_info == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    // 查找要更新的设备
    list_node_t *list_node = device_list_find_by_id(manager->device_list, device_id);
    if (list_node == NULL) {
        return DEVICE_ERROR_NOT_FOUND;
    }

    // 验证设备ID是否匹配（防止误更新）
    device_info_t *current_device = (device_info_t *)list_node->data;
    if (current_device->id != device_id) {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    // 备份当前状态，用于记录状态变化
    device_state_t old_state = current_device->state;

    // 使用memcpy复制新的设备信息（确保完整复制所有字段）
    memcpy(list_node->data, new_info, sizeof(device_info_t));

    // 设备信息已更新

    return DEVICE_OK;
}

device_error_t device_manager_control(device_manager_t *manager, uint32_t device_id,
                                      device_type_t type, const void *control_data) {
    if(manager == NULL || control_data == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    list_node_t *list_node = device_list_find_by_id(manager->device_list, device_id);
    if (list_node == NULL) {
        return DEVICE_ERROR_NOT_FOUND;
    }

    device_info_t *current_device = (device_info_t *)list_node->data;
    if (current_device->id != device_id) {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    // 记录设备控制前的状态
    device_state_t old_state = current_device->state;
    uint32_t old_timestamp = current_device->timestamp;

    switch (type) {
        case DEVICE_TYPE_SWITCH: {
            switch_data_t *switch_data = (switch_data_t *)control_data;
            current_device->params.switch_data.state = switch_data->state;
            current_device->params.switch_data.brightness = switch_data->brightness;
            break;
        }
        case DEVICE_TYPE_NUMBER: {
            number_data_t *number_data = (number_data_t *)control_data;
            // 验证数值范围
            if (number_data->value < current_device->params.number_data.min ||
                number_data->value > current_device->params.number_data.max) {
                return DEVICE_ERROR_INVALID_PARAM;
            }
            current_device->params.number_data.value = number_data->value;
            break;
        }
        case DEVICE_TYPE_MODE: {
            mode_data_t *mode_data = (mode_data_t *)control_data;
            if (mode_data->mode >= current_device->params.mode_data.max_modes) {
                return DEVICE_ERROR_INVALID_PARAM;
            }
            current_device->params.mode_data.mode = mode_data->mode;
            break;
        }
        case DEVICE_TYPE_SENSOR:
            // 传感器设备通常不被控制，只读取数据
            return DEVICE_ERROR_INVALID_PARAM;
        default:
            return DEVICE_ERROR_INVALID_PARAM;
    }

    // 更新时间戳
    current_device->timestamp = (uint32_t)time(NULL);

    // 使用utils日志系统记录设备控制
    char control_details[128];
    switch (type) {
        case DEVICE_TYPE_SWITCH: {
            switch_data_t *switch_data = (switch_data_t *)control_data;
            snprintf(control_details, sizeof(control_details),
                    "State=%s, Brightness=%d",
                    switch_data->state ? "ON" : "OFF", switch_data->brightness);
            break;
        }
        case DEVICE_TYPE_NUMBER: {
            number_data_t *number_data = (number_data_t *)control_data;
            snprintf(control_details, sizeof(control_details),
                    "Value=%.2f", number_data->value);
            break;
        }
        case DEVICE_TYPE_MODE: {
            mode_data_t *mode_data = (mode_data_t *)control_data;
            snprintf(control_details, sizeof(control_details),
                    "Mode=%d/%d", mode_data->mode, current_device->params.mode_data.max_modes);
            break;
        }
        default:
            strncpy(control_details, "Control applied", sizeof(control_details) - 1);
            break;
    }

    device_manager_log(current_device, "CONTROLLED", control_details);

    // TODO: 添加MQTT消息发布逻辑


    return DEVICE_OK;
}


// 获取设备状态
device_error_t device_manager_get_state(device_manager_t *manager, uint32_t device_id, device_state_t *state){
    if (manager == NULL || state == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    list_node_t *list_node = device_list_find_by_id(manager->device_list, device_id);
    if(list_node == NULL) {
        return DEVICE_ERROR_NOT_FOUND;
    }

    device_info_t *current_device = (device_info_t *)list_node->data;
    *state = current_device->state;
    return DEVICE_OK;
}

// 获取分组设备列表
device_error_t device_manager_get_group_list(device_manager_t *manager, uint8_t group,
                                             device_info_t **devices, uint32_t *count){
    if (manager == NULL || devices == NULL || count == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    // 首先计算分组中的设备数量
    uint32_t group_count = 0;
    list_node_t *current = manager->device_list->head;
    while (current) {
        device_info_t *device = (device_info_t *)current->data;
        if (device->group == group) {
            group_count++;
        }
        current = current->next;
    }

    if (group_count == 0) {
        *devices = NULL;
        *count = 0;
        return DEVICE_OK;
    }

    // 分配内存存储设备数组
    *devices = (device_info_t *)malloc(group_count * sizeof(device_info_t));
    if (*devices == NULL) {
        return DEVICE_ERROR_MEMORY;
    }

    // 填充设备数组
    uint32_t index = 0;
    current = manager->device_list->head;
    while (current && index < group_count) {
        device_info_t *device = (device_info_t *)current->data;
        if (device->group == group) {
            (*devices)[index] = *device;
            index++;
        }
        current = current->next;
    }

    *count = group_count;
    LOG_DEBUG("Retrieved %u devices from group %u", group_count, group);
    return DEVICE_OK;
}

// 获取所有设备列表
device_error_t device_manager_get_all_list(device_manager_t *manager,
                                           device_info_t **devices, uint32_t *count){
    if (manager == NULL || devices == NULL || count == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    // 计算设备总数
    uint32_t total_count = 0;
    list_node_t *current = manager->device_list->head;
    while (current) {
        total_count++;
        current = current->next;
    }

    if (total_count == 0) {
        *devices = NULL;
        *count = 0;
        return DEVICE_OK;
    }

    // 分配内存存储设备数组
    *devices = (device_info_t *)malloc(total_count * sizeof(device_info_t));
    if (*devices == NULL) {
        return DEVICE_ERROR_MEMORY;
    }

    // 填充设备数组
    uint32_t index = 0;
    current = manager->device_list->head;
    while (current && index < total_count) {
        device_info_t *device = (device_info_t *)current->data;
        (*devices)[index] = *device;
        index++;
        current = current->next;
    }

    *count = total_count;
    LOG_DEBUG("Retrieved all %u devices from system", total_count);
    return DEVICE_OK;
}

// 获取设备日志 - 改为使用utils日志系统，不再返回自定义日志
device_error_t device_manager_get_logs(device_manager_t *manager, uint32_t device_id,
                                       void **logs, uint32_t *count){
    // 由于使用utils日志系统，不再提供此功能
    if (logs != NULL) *logs = NULL;
    if (count != NULL) *count = 0;

    LOG_WARN("Device log retrieval deprecated - using utils logging system");
    return DEVICE_ERROR_INVALID_PARAM;
}

// 设备状态检查（检查单个设备是否在线）
device_error_t device_manager_check_device(device_manager_t *manager, uint32_t device_id){
    if (manager == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    list_node_t *list_node = device_list_find_by_id(manager->device_list, device_id);
    if (list_node == NULL) {
        return DEVICE_ERROR_NOT_FOUND;
    }

    device_info_t *device = (device_info_t *)list_node->data;

    // 简单的心跳检查：如果设备超过60秒没有更新，标记为离线
    uint32_t current_time = (uint32_t)time(NULL);
    device_state_t old_state = device->state;

    if (current_time - device->timestamp > 60) {
        device->state = DEVICE_STATE_OFFLINE;
    } else {
        device->state = DEVICE_STATE_ONLINE;
    }

    // 如果状态发生变化，记录日志
    if (old_state != device->state) {
        const char *state_str = (device->state == DEVICE_STATE_OFFLINE) ? "OFFLINE" : "ONLINE";
        device_manager_log(device, "STATUS_CHANGED", state_str);
    }

    return DEVICE_OK;
}

// 批量状态检查
device_error_t device_manager_check_all(device_manager_t *manager){
    if (manager == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    LOG_INFO("Starting device health check for all devices");

    list_node_t *current = manager->device_list->head;
    device_error_t result = DEVICE_OK;
    uint32_t online_count = 0, offline_count = 0;

    while (current) {
        device_info_t *device = (device_info_t *)current->data;
        device_error_t check_result = device_manager_check_device(manager, device->id);

        // 统计在线/离线设备数量
        if (device->state == DEVICE_STATE_ONLINE) {
            online_count++;
        } else {
            offline_count++;
        }

        // 如果有设备检查失败，继续检查其他设备但记录错误
        if (check_result != DEVICE_OK) {
            result = check_result;
            LOG_ERROR("Failed to check device ID: %u", device->id);
        }

        current = current->next;
    }

    LOG_INFO("Device health check completed - Online: %u, Offline: %u", online_count, offline_count);
    return result;
}

