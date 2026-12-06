#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "device_manage.h"
#include "list.h"
#include "log.h"

list_node_t *device_list_find_by_id(list_t *list, uint32_t device_id) {
    if (list == NULL) return NULL;
    list_node_t *current = list->head;
    while (current) {
        device_info_t *deviceInfo = (device_info_t *)current->data;
        if (deviceInfo->id == device_id) return current;
        current = current->next;
    }
    return NULL;
}

static list_node_t *device_list_find_by_unique_id(list_t *list, const char *unique_id) {
    if (list == NULL || unique_id == NULL || unique_id[0] == '\0') return NULL;
    list_node_t *current = list->head;
    while (current) {
        device_info_t *deviceInfo = (device_info_t *)current->data;
        if (deviceInfo->unique_id[0] != '\0' && strcmp(deviceInfo->unique_id, unique_id) == 0) {
            return current;
        }
        current = current->next;
    }
    return NULL;
}

static uint32_t allocate_next_device_id_unlocked(device_manager_t *manager) {
    uint32_t candidate = manager->next_device_id;
    if (candidate == 0) {
        candidate = 1;
    }
    while (device_list_find_by_id(manager->device_list, candidate) != NULL) {
        candidate++;
        if (candidate == 0) {
            candidate = 1;
        }
    }
    manager->next_device_id = (candidate + 1 == 0) ? 1 : (candidate + 1);
    return candidate;
}

// 内部函数：记录设备管理日志
static void device_manager_log(const device_info_t *device, const char *action, const char *details) {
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

static void copy_string_safe(char *dst, size_t dst_size, const char *src) {
    if (dst == NULL || dst_size == 0 || src == NULL) return;
    strncpy(dst, src, dst_size - 1);
    dst[dst_size - 1] = '\0';
}

static device_error_t device_check_node_unlocked(device_info_t *device) {
    if (device == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    // 简单的心跳检查：如果设备超过60秒没有更新，标记为离线
    uint32_t current_time = (uint32_t)time(NULL);
    device_state_t old_state = device->state;

    if (current_time >= device->timestamp && (current_time - device->timestamp > 60)) {
        device->state = DEVICE_STATE_OFFLINE;
    } else if (device->state != DEVICE_STATE_OFFLINE) {
        device->state = DEVICE_STATE_ONLINE;
    }

    // 如果状态发生变化，记录日志
    if (old_state != device->state) {
        const char *state_str = (device->state == DEVICE_STATE_OFFLINE) ? "OFFLINE" : "ONLINE";
        device_manager_log(device, "STATUS_CHANGED", state_str);
    }

    return DEVICE_OK;
}

device_error_t device_manager_init(device_manager_t *manager) {
    if (manager == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    manager->device_list = list_init(sizeof(device_info_t));
    if (!manager->device_list) {
        return DEVICE_ERROR_MEMORY;
    }

    if (pthread_mutex_init(&manager->lock, NULL) != 0) {
        free(manager->device_list);
        manager->device_list = NULL;
        return DEVICE_ERROR_MEMORY;
    }

    manager->next_device_id = 1;

    LOG_INFO("Device manager initialized successfully");
    return DEVICE_OK;
}

void device_manager_destroy(device_manager_t *manager) {
    if (!manager) return;

    LOG_INFO("Device manager shutting down...");

    pthread_mutex_lock(&manager->lock);
    if (manager->device_list) {
        list_clear(manager->device_list);
        free(manager->device_list);
        manager->device_list = NULL;
    }
    pthread_mutex_unlock(&manager->lock);

    pthread_mutex_destroy(&manager->lock);

    // log_list 不再使用，无需清理
    free(manager);

    LOG_INFO("Device manager destroyed");
}

device_error_t device_manager_add(device_manager_t *manager, const device_info_t *device) {
    if (manager == NULL || device == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    pthread_mutex_lock(&manager->lock);

    device_info_t new_device = *device;
    if (new_device.unique_id[0] != '\0' &&
        device_list_find_by_unique_id(manager->device_list, new_device.unique_id) != NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_DUPLICATE;
    }

    // 如果设备ID为0，自动分配一个新ID
    if (new_device.id == 0) {
        new_device.id = allocate_next_device_id_unlocked(manager);
    } else {
        // 检查设备是否已经存在
        if (device_list_find_by_id(manager->device_list, new_device.id) != NULL) {
            pthread_mutex_unlock(&manager->lock);
            return DEVICE_ERROR_DUPLICATE;
        }
        if (new_device.id >= manager->next_device_id) {
            manager->next_device_id = new_device.id + 1;
        }
    }

    // 设置时间戳
    new_device.timestamp = (uint32_t)time(NULL);

    list_node_t *new_node = list_node_creat(&new_device, sizeof(device_info_t));
    if (new_node == NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_MEMORY;
    }

    uint8_t ret = list_tail_insert(manager->device_list, new_node);
    if (ret != 0) {
        free(new_node);
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_MEMORY;
    }

    pthread_mutex_unlock(&manager->lock);

    // 使用utils日志系统记录设备添加
    device_manager_log(&new_device, "ADDED", "New device registered to system");

    return DEVICE_OK;
}

device_error_t device_manager_upsert_discovered(device_manager_t *manager,
                                                const device_info_t *device,
                                                uint32_t *out_device_id,
                                                bool *out_created) {
    if (manager == NULL || device == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    if (device->unique_id[0] == '\0' && device->id == 0) {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&manager->lock);

    list_node_t *existing = NULL;
    if (device->unique_id[0] != '\0') {
        existing = device_list_find_by_unique_id(manager->device_list, device->unique_id);
    }
    if (existing == NULL && device->id != 0) {
        existing = device_list_find_by_id(manager->device_list, device->id);
    }

    if (existing != NULL) {
        device_info_t *current = (device_info_t *)existing->data;

        if (device->name[0] != '\0') {
            copy_string_safe(current->name, sizeof(current->name), device->name);
        }
        if (device->label[0] != '\0') {
            copy_string_safe(current->label, sizeof(current->label), device->label);
        }
        if (device->type < DEVICE_TYPE_MAX) {
            current->type = device->type;
        }
        if (device->group != 0) {
            current->group = device->group;
        }
        if (device->unique_id[0] != '\0') {
            copy_string_safe(current->unique_id, sizeof(current->unique_id), device->unique_id);
        }
        if (device->state_topic[0] != '\0') {
            copy_string_safe(current->state_topic, sizeof(current->state_topic), device->state_topic);
        }
        if (device->command_topic[0] != '\0') {
            copy_string_safe(current->command_topic, sizeof(current->command_topic), device->command_topic);
        }

        // 更新数值/传感器类元信息（例如单位、上下限）
        if (current->type == DEVICE_TYPE_NUMBER || current->type == DEVICE_TYPE_SENSOR) {
            if (device->params.number_data.unit[0] != '\0') {
                copy_string_safe(current->params.number_data.unit,
                                 sizeof(current->params.number_data.unit),
                                 device->params.number_data.unit);
            }
            if (device->params.number_data.min != 0.0f || device->params.number_data.max != 0.0f) {
                current->params.number_data.min = device->params.number_data.min;
                current->params.number_data.max = device->params.number_data.max;
            }
        }

        current->state = DEVICE_STATE_ONLINE;
        current->timestamp = (uint32_t)time(NULL);

        device_info_t snapshot = *current;
        pthread_mutex_unlock(&manager->lock);

        if (out_device_id != NULL) {
            *out_device_id = snapshot.id;
        }
        if (out_created != NULL) {
            *out_created = false;
        }

        device_manager_log(&snapshot, "DISCOVERY_UPDATED", "Duplicate discovery refreshed metadata");
        return DEVICE_OK;
    }

    device_info_t new_device = *device;
    if (new_device.id == 0 || device_list_find_by_id(manager->device_list, new_device.id) != NULL) {
        new_device.id = allocate_next_device_id_unlocked(manager);
    } else if (new_device.id >= manager->next_device_id) {
        manager->next_device_id = new_device.id + 1;
    }

    new_device.state = DEVICE_STATE_ONLINE;
    new_device.timestamp = (uint32_t)time(NULL);

    list_node_t *new_node = list_node_creat(&new_device, sizeof(device_info_t));
    if (new_node == NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_MEMORY;
    }

    if (list_tail_insert(manager->device_list, new_node) != 0) {
        free(new_node);
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_MEMORY;
    }

    pthread_mutex_unlock(&manager->lock);

    if (out_device_id != NULL) {
        *out_device_id = new_device.id;
    }
    if (out_created != NULL) {
        *out_created = true;
    }

    device_manager_log(&new_device, "DISCOVERED", "Device auto-registered via discovery");
    return DEVICE_OK;
}

device_error_t device_manager_remove(device_manager_t *manager, uint32_t device_id) {
    if (manager == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    pthread_mutex_lock(&manager->lock);
    list_node_t *list_node = device_list_find_by_id(manager->device_list, device_id);
    if (list_node == NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_NOT_FOUND;
    }

    if (list_pos_del(manager->device_list, list_node) == 0) {
        free(list_node);
    }
    pthread_mutex_unlock(&manager->lock);
    return DEVICE_OK;
}

device_error_t device_manager_find(device_manager_t *manager, uint32_t device_id,
                                   device_info_t **device) {
    if (manager == NULL || device == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    pthread_mutex_lock(&manager->lock);
    list_node_t *list_node = device_list_find_by_id(manager->device_list, device_id);
    if (list_node == NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_NOT_FOUND;
    }

    *device = (device_info_t *)list_node->data;
    pthread_mutex_unlock(&manager->lock);
    return DEVICE_OK;
}

device_error_t device_manager_find_by_unique_id(device_manager_t *manager,
                                                const char *unique_id,
                                                device_info_t *out_device) {
    if (manager == NULL || unique_id == NULL || out_device == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }
    if (unique_id[0] == '\0') {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&manager->lock);
    list_node_t *list_node = device_list_find_by_unique_id(manager->device_list, unique_id);
    if (list_node == NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_NOT_FOUND;
    }

    *out_device = *(const device_info_t *)list_node->data;
    pthread_mutex_unlock(&manager->lock);
    return DEVICE_OK;
}

device_error_t device_manager_set_state_by_unique_id(device_manager_t *manager,
                                                     const char *unique_id,
                                                     device_state_t state) {
    if (manager == NULL || unique_id == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }
    if (unique_id[0] == '\0') {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&manager->lock);
    list_node_t *list_node = device_list_find_by_unique_id(manager->device_list, unique_id);
    if (list_node == NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_NOT_FOUND;
    }

    device_info_t *current = (device_info_t *)list_node->data;
    current->state = state;
    if (state == DEVICE_STATE_ONLINE) {
        current->timestamp = (uint32_t)time(NULL);
    }
    device_info_t snapshot = *current;
    pthread_mutex_unlock(&manager->lock);

    const char *state_str = (state == DEVICE_STATE_ONLINE) ? "ONLINE" : "OFFLINE";
    device_manager_log(&snapshot, "STATE_SET", state_str);
    return DEVICE_OK;
}

device_error_t device_manager_count(device_manager_t *manager, uint32_t *count) {
    if (manager == NULL || count == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    pthread_mutex_lock(&manager->lock);
    uint32_t total = 0;
    list_node_t *current = manager->device_list->head;
    while (current) {
        total++;
        current = current->next;
    }
    pthread_mutex_unlock(&manager->lock);

    *count = total;
    return DEVICE_OK;
}

device_error_t device_manager_update(device_manager_t *manager, uint32_t device_id, const device_info_t *new_info) {
    if (manager == NULL || new_info == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    pthread_mutex_lock(&manager->lock);

    // 查找要更新的设备
    list_node_t *list_node = device_list_find_by_id(manager->device_list, device_id);
    if (list_node == NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_NOT_FOUND;
    }

    // 验证设备ID是否匹配（防止误更新）
    device_info_t *current_device = (device_info_t *)list_node->data;
    if (current_device->id != device_id) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_INVALID_PARAM;
    }

    // 使用memcpy复制新的设备信息（确保完整复制所有字段）
    memcpy(list_node->data, new_info, sizeof(device_info_t));

    pthread_mutex_unlock(&manager->lock);

    return DEVICE_OK;
}

device_error_t device_manager_control(device_manager_t *manager, uint32_t device_id,
                                      device_type_t type, const void *control_data) {
    if (manager == NULL || control_data == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    pthread_mutex_lock(&manager->lock);

    list_node_t *list_node = device_list_find_by_id(manager->device_list, device_id);
    if (list_node == NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_NOT_FOUND;
    }

    device_info_t *current_device = (device_info_t *)list_node->data;
    if (current_device->id != device_id) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_INVALID_PARAM;
    }

    switch (type) {
        case DEVICE_TYPE_SWITCH: {
            const switch_data_t *switch_data = (const switch_data_t *)control_data;
            current_device->params.switch_data.state = switch_data->state;
            current_device->params.switch_data.brightness = switch_data->brightness;
            break;
        }
        case DEVICE_TYPE_NUMBER: {
            const number_data_t *number_data = (const number_data_t *)control_data;
            // 验证数值范围
            if (number_data->value < current_device->params.number_data.min ||
                number_data->value > current_device->params.number_data.max) {
                pthread_mutex_unlock(&manager->lock);
                return DEVICE_ERROR_INVALID_PARAM;
            }
            current_device->params.number_data.value = number_data->value;
            break;
        }
        case DEVICE_TYPE_MODE: {
            const mode_data_t *mode_data = (const mode_data_t *)control_data;
            if (mode_data->mode >= current_device->params.mode_data.max_modes) {
                pthread_mutex_unlock(&manager->lock);
                return DEVICE_ERROR_INVALID_PARAM;
            }
            current_device->params.mode_data.mode = mode_data->mode;
            break;
        }
        case DEVICE_TYPE_SENSOR:
            // 传感器设备通常不被控制，只读取数据
            pthread_mutex_unlock(&manager->lock);
            return DEVICE_ERROR_INVALID_PARAM;
        default:
            pthread_mutex_unlock(&manager->lock);
            return DEVICE_ERROR_INVALID_PARAM;
    }

    // 更新时间戳
    current_device->timestamp = (uint32_t)time(NULL);
    device_info_t snapshot = *current_device;

    pthread_mutex_unlock(&manager->lock);

    // 使用utils日志系统记录设备控制
    char control_details[128];
    switch (type) {
        case DEVICE_TYPE_SWITCH: {
            const switch_data_t *switch_data = (const switch_data_t *)control_data;
            snprintf(control_details, sizeof(control_details),
                    "State=%s, Brightness=%d",
                    switch_data->state ? "ON" : "OFF", switch_data->brightness);
            break;
        }
        case DEVICE_TYPE_NUMBER: {
            const number_data_t *number_data = (const number_data_t *)control_data;
            snprintf(control_details, sizeof(control_details),
                    "Value=%.2f", number_data->value);
            break;
        }
        case DEVICE_TYPE_MODE: {
            const mode_data_t *mode_data = (const mode_data_t *)control_data;
            snprintf(control_details, sizeof(control_details),
                    "Mode=%d/%d", mode_data->mode, snapshot.params.mode_data.max_modes);
            break;
        }
        default:
            copy_string_safe(control_details, sizeof(control_details), "Control applied");
            break;
    }

    device_manager_log(&snapshot, "CONTROLLED", control_details);

    // TODO: 添加MQTT消息发布逻辑

    return DEVICE_OK;
}

// 获取设备状态
device_error_t device_manager_get_state(device_manager_t *manager, uint32_t device_id, device_state_t *state) {
    if (manager == NULL || state == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    pthread_mutex_lock(&manager->lock);
    list_node_t *list_node = device_list_find_by_id(manager->device_list, device_id);
    if (list_node == NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_NOT_FOUND;
    }

    device_info_t *current_device = (device_info_t *)list_node->data;
    *state = current_device->state;
    pthread_mutex_unlock(&manager->lock);
    return DEVICE_OK;
}

// 获取分组设备列表
device_error_t device_manager_get_group_list(device_manager_t *manager, uint8_t group,
                                             device_info_t **devices, uint32_t *count) {
    if (manager == NULL || devices == NULL || count == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    pthread_mutex_lock(&manager->lock);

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
        pthread_mutex_unlock(&manager->lock);
        *devices = NULL;
        *count = 0;
        return DEVICE_OK;
    }

    // 分配内存存储设备数组
    *devices = (device_info_t *)malloc(group_count * sizeof(device_info_t));
    if (*devices == NULL) {
        pthread_mutex_unlock(&manager->lock);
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

    pthread_mutex_unlock(&manager->lock);

    *count = group_count;
    LOG_DEBUG("Retrieved %u devices from group %u", group_count, group);
    return DEVICE_OK;
}

// 获取所有设备列表
device_error_t device_manager_get_all_list(device_manager_t *manager,
                                           device_info_t **devices, uint32_t *count) {
    if (manager == NULL || devices == NULL || count == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    pthread_mutex_lock(&manager->lock);

    // 计算设备总数
    uint32_t total_count = 0;
    list_node_t *current = manager->device_list->head;
    while (current) {
        total_count++;
        current = current->next;
    }

    if (total_count == 0) {
        pthread_mutex_unlock(&manager->lock);
        *devices = NULL;
        *count = 0;
        return DEVICE_OK;
    }

    // 分配内存存储设备数组
    *devices = (device_info_t *)malloc(total_count * sizeof(device_info_t));
    if (*devices == NULL) {
        pthread_mutex_unlock(&manager->lock);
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

    pthread_mutex_unlock(&manager->lock);

    *count = total_count;
    LOG_DEBUG("Retrieved all %u devices from system", total_count);
    return DEVICE_OK;
}

// 获取设备日志 - 改为使用utils日志系统，不再返回自定义日志
device_error_t device_manager_get_logs(device_manager_t *manager, uint32_t device_id,
                                       void **logs, uint32_t *count) {
    (void)manager;
    (void)device_id;
    // 由于使用utils日志系统，不再提供此功能
    if (logs != NULL) *logs = NULL;
    if (count != NULL) *count = 0;

    LOG_WARN("Device log retrieval deprecated - using utils logging system");
    return DEVICE_ERROR_INVALID_PARAM;
}

// 设备状态检查（检查单个设备是否在线）
device_error_t device_manager_check_device(device_manager_t *manager, uint32_t device_id) {
    if (manager == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    pthread_mutex_lock(&manager->lock);

    list_node_t *list_node = device_list_find_by_id(manager->device_list, device_id);
    if (list_node == NULL) {
        pthread_mutex_unlock(&manager->lock);
        return DEVICE_ERROR_NOT_FOUND;
    }

    device_error_t res = device_check_node_unlocked((device_info_t *)list_node->data);
    pthread_mutex_unlock(&manager->lock);
    return res;
}

// 批量状态检查
device_error_t device_manager_check_all(device_manager_t *manager) {
    if (manager == NULL) {
        return DEVICE_ERROR_NULL_PTR;
    }

    LOG_INFO("Starting device health check for all devices");

    pthread_mutex_lock(&manager->lock);

    list_node_t *current = manager->device_list->head;
    device_error_t result = DEVICE_OK;
    uint32_t online_count = 0, offline_count = 0;

    while (current) {
        device_info_t *device = (device_info_t *)current->data;
        device_error_t check_result = device_check_node_unlocked(device);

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

    pthread_mutex_unlock(&manager->lock);

    LOG_INFO("Device health check completed - Online: %u, Offline: %u", online_count, offline_count);
    return result;
}
