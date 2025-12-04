

#include "list.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../log/log.h"

/**
 * 创建一个新的链表
 * size: 链表中每个节点存储数据的大小
 * return: 返回创建好的链表指针，创建失败返回NULL
 */
list_t *list_init(uint8_t size)
{
    list_t *list = (list_t *)malloc(sizeof(list_t));
    if (list == NULL) {
        return NULL;
    }
    list->head = NULL;
    list->tail = NULL;
    list->size = size;
    return list;
}

/**
 * 打印链表里的所有值
 * list: 传入需要打印的链表
 */
void list_print(list_t *list){
    if(list == NULL)return;
    list_node_t *curnode = list->head;
    uint8_t count = 0;
    while(curnode != NULL){
        LOG_DEBUG("node:%d, value:", count);
        // 根据元素大小打印数据
        if(list->size > 0){
            printf("[");
            for(uint8_t i = 0; i < list->size; i++){
                LOG_DEBUG("%u", curnode->data[i]);
                if(i < list->size - 1) LOG_DEBUG(", ");
            }
            LOG_DEBUG("]");
        }else{
            LOG_DEBUG("[empty]");
        }
        curnode = curnode->next;
        count++;
    }
}

void list_clear(list_t *list){
    if(list == NULL)return;
    list_node_t *curnode = list->head;
    while(curnode != NULL){
        list_node_t *temp = curnode;
        curnode = curnode->next;
        free(temp);
    }
    list->head = NULL;
    list->tail = NULL;
}

/**
 * 创建一个新的链表节点
 * data: 节点存储的数据
 * return: 返回创建好的节点指针，创建失败返回NULL
 */
list_node_t *list_node_creat(const void *data, uint8_t size){
    list_node_t *newnode = malloc(sizeof(list_node_t) + size);
    if (newnode == NULL) {
        return NULL;
    }
    memcpy(newnode->data, data, size);
    newnode->prev = NULL;
    newnode->next = NULL;
    return newnode;
}

uint8_t list_tail_insert(list_t *list, list_node_t *newnode){
    if(list == NULL || newnode == NULL){
        return 1;
    }
    if(list->head == NULL){
        list->head = newnode;
        list->tail = newnode;
    }else{
        list->tail->next = newnode;
        newnode->prev = list->tail;
        list->tail = newnode;
    }
    return 0;
}


uint8_t list_head_insert(list_t *list, list_node_t *newnode){
    if(list == NULL){
        return 1;
    }
    if(list->head == NULL){
        list->head = newnode;
        list->tail = newnode;
    }else{
        list->head->prev = newnode;
        newnode->next = list->head;
        list->head = newnode;
    }
    return 0;
}

uint8_t list_posInsert_after(list_t *list, list_node_t *pos, list_node_t *newnode){
    if(list == NULL || pos == NULL || newnode == NULL){
        return 1;//传入参数错误
    }
    list_node_t *curnode = list->head;
    while(curnode != pos && curnode != NULL){
        curnode = curnode->next;
    }
    if(curnode == NULL){
        return 2;//未找到节点
    }
    list_node_t *tempnode = curnode->next;
    pos->next = newnode;
    newnode->prev = curnode;
    newnode->next = tempnode;
    if(tempnode != NULL){
        tempnode->prev = newnode;
    }else{
        list->tail = newnode;
    }
    return 0;
}

uint8_t list_posInsert_prev(list_t *list, list_node_t *pos, list_node_t *newnode){
    if(list == NULL || pos == NULL || newnode == NULL){
        return 1;//传入参数错误
    }
    if(pos == list->head){
        list_head_insert(list,newnode);
    }else{
        list_node_t *curnode = list->head;
        while(curnode != pos && curnode != NULL){
            curnode = curnode->next;
        }
        if(curnode == NULL){
            return 2;// 未找到节点
        }else{
            list_node_t *tempnode = pos->prev;
            pos->prev = newnode;
            newnode->next = pos;
            newnode->prev = tempnode;
            tempnode->next = newnode;
        }

    }
    return 0;
}

uint8_t list_pos_del(list_t *list, list_node_t *node){
    if(list == NULL || node == NULL){
        return 1;
    }
    list_node_t *curnode = list->head;
    while(curnode != node && curnode != NULL){
        curnode = curnode->next;
    }
    if(curnode == NULL){
        return 2;// 未找到节点
    }
    
    // 2. 记录node的前驱和后继
    list_node_t *prev_node = node->prev;
    list_node_t *next_node = node->next;
    // 3. 处理前驱节点的链接
    if (prev_node != NULL) {
        prev_node->next = next_node; // 前驱的next指向后继
    } else {
        list->head = next_node; // 若无前驱（node是头节点），更新head为后继
    }
    // 4. 处理后继节点的链接
    if (next_node != NULL) {
        next_node->prev = prev_node; // 后继的prev指向前驱
    } else {
        list->tail = prev_node; // 若无后继（node是尾节点），更新tail为前驱
    }
    return 0;
}

uint8_t list_tail_del(list_t *list){
    if (list == NULL || list->tail == NULL) {  // 空链表直接返回错误
        return 1;
    }
    return list_pos_del(list, list->tail);
}


uint8_t list_head_del(list_t *list){
    if(list == NULL || list->head == NULL){  // 空链表直接返回错误
        return 1;
    }
    return list_pos_del(list, list->head);
}

list_node_t *list_find_data(list_t *list, const void *data)
{
    if(list == NULL || data == NULL)return NULL;
    list_node_t *curnode = list->head;
    while (curnode != NULL){
        // 使用memcmp比较数据，确保比较整个数据块
        if(memcmp(curnode->data, data, list->size) == 0){
            return curnode; // 找到匹配的数据
        }
        curnode = curnode->next;
    }
    return NULL; // 未找到匹配的数据
}
