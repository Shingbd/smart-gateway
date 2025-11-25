#include <stdlib.h>
#include "device_manage.h"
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
    device_manager_add_log(manager, device->id, "设备已添加");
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
