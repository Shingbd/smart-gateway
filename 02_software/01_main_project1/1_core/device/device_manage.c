#include <stdlib.h>
#include "device_manage.h"

#include <string.h>
#include "mqtt_platform.h"
#include "list.h"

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


device_error_t device_manager_init(device_manager_t *manager, uint8_t max_log_count){
    if(manager == NULL){
        return DEVICE_ERROR_NULL_PTR;
    }
    manager->device_list = list_init(sizeof(device_info_t));
    manager->log_list = list_init(sizeof(device_log_t));
    if(!manager->device_list || !manager->log_list){
        device_manager_destroy(manager);
        return DEVICE_ERROR_MEMORY;
    }
    manager->log_max_count = max_log_count;
    manager->next_device_id = 1;
    return DEVICE_OK;
}

void device_manager_destroy(device_manager_t *manager){
    if (!manager) return;

    if(manager->device_list){
        list_clear(manager->device_list);
        free(manager->device_list);
    }
    if(manager->log_list){
        list_clear(manager->log_list);
        free(manager->log_list);
    }
    free(manager);
}

device_error_t device_manager_add(device_manager_t *manager, const device_info_t *device){
    if(manager == NULL || device == NULL){
        return DEVICE_ERROR_NULL_PTR;
    }

    // 设备是否已经存在
    if(device_list_find_by_id(manager->device_list, device->id) != NULL){
        return DEVICE_ERROR_DUPLICATE;
    }
    if (device->id == 0) {
        return DEVICE_ERROR_INVALID_PARAM;
    }
    uint8_t ret;
    list_node_t *new_node = list_node_creat(device,sizeof(device_info_t));
    if(new_node == NULL)return DEVICE_ERROR_MEMORY;
    ret = list_tail_insert(manager->device_list, new_node);
    if(ret != 0){
        free(new_node);
        return DEVICE_ERROR_MEMORY;
    }
    // 设备已添加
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
    switch (type) {
        case DEVICE_TYPE_SWITCH:
            switch_data_t *switch_data = (switch_data_t *)control_data;
            current_device->params.switch_data_t.state = switch_data->state;
            current_device->params.switch_data_t.brightness = switch_data->brightness;
            break;
        case DEVICE_TYPE_NUMBER:
            number_data_t *number_data = (number_data_t *)control_data;
            current_device->params.number_data_t.value = number_data->value;
            break;
        case DEVICE_TYPE_MODE:
            mode_data_t *mode_data = (mode_data_t *)control_data;
            current_device->params.mode_data_t.mode = mode_data->mode;
            break;
        case DEVICE_TYPE_SENSOR:
            break;
        default:
            break;
    }
    // 这里写消息发布逻辑

}


// 获取设备状态
device_error_t device_manager_get_state(device_manager_t *manager, uint32_t device_id, device_state_t *state){

}

// 获取分组设备列表
device_error_t device_manager_get_group_list(device_manager_t *manager, uint8_t group,
                                             device_info_t **devices, uint32_t *count){

                                             }

// 获取所有设备列表
device_error_t device_manager_get_all_list(device_manager_t *manager,
                                           device_info_t **devices, uint32_t *count){

                                           }


// 获取设备日志
device_error_t device_manager_get_logs(device_manager_t *manager, uint32_t device_id,
                                       device_log_t **logs, uint32_t *count){

                                       }

// 设备状态检查
device_error_t device_manager_check_device(device_manager_t *manager, uint32_t device_id){

}

// 批量状态检查
device_error_t device_manager_check_all(device_manager_t *manager){
    
}