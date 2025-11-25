/**
 * 双向不循环链表
 * 作者：sky
 * 版本：v1.0
 * 日期：2025.11.20
 */


#ifndef _LIST_H
#define _LIST_H

#include <stddef.h>
#include <stdint.h>

typedef struct list_node{
    struct list_node *prev;
    struct list_node *next;
    uint8_t data[];  // 柔性数组成员必须放在结构体末尾
}list_node_t;

typedef struct list{
    list_node_t *head;
    list_node_t *tail;
    size_t size;//每个元素的大小
}list_t;

void list_print(list_t *list);
void list_clear(list_t *list);
list_t *list_init(uint8_t size);
list_node_t *list_node_creat(const void *data, uint8_t size);
uint8_t list_tail_insert(list_t *list, list_node_t *newnode);
uint8_t list_head_insert(list_t *list, list_node_t *newnode);
uint8_t list_posInsert_after(list_t *list, list_node_t *pos, list_node_t *newnode);
uint8_t list_posInsert_prev(list_t *list, list_node_t *pos, list_node_t *newnode);
uint8_t list_pos_del(list_t *list, list_node_t *node);
uint8_t list_tail_del(list_t *list);
uint8_t list_head_del(list_t *list);
list_node_t *list_find_data(list_t *list, const void *data);




#endif // _LIST_H
