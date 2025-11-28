//
// Created by sky on 2025/11/28.
//

#include "../../01_inc/utils/log.h"

#include <stdatomic.h> // 原子操作
#include <stdlib.h>
#include <string.h>



// 创建环形缓冲区
ring_buffer_t* ring_buffer_create(size_t capacity, size_t item_size) {
    ring_buffer_t *rb = malloc(sizeof(ring_buffer_t));
    if (!rb) return NULL;

    rb->buffer = aligned_alloc(64, capacity * item_size); // 64字节对齐
    if (!rb->buffer) {
        free(rb);
        return NULL;
    }

    rb->capacity = capacity;
    rb->item_size = item_size;
    atomic_store(&rb->head, 0);// 原子性写入值
    atomic_store(&rb->tail, 0);
    atomic_store(&rb->count, 0);

    return rb;
}

// 无锁写入（多生产者）
int ring_buffer_push(ring_buffer_t *rb, const void *item) {
    size_t current_count = atomic_load(&rb->count);// 原子读取

    // 检查缓冲区是否已满
    if (current_count >= rb->capacity) {
        return -1; // 缓冲区满
    }

    size_t head = atomic_load(&rb->head);
    size_t next_head = (head + 1) % rb->capacity; //实现环形

    // 相等则更新到next_head，不相等则更新到head
    if (!atomic_compare_exchange_weak(&rb->head, &head, next_head)) {
        return -1; // CAS失败
    }

    // 复制数据到缓冲区
    memcpy((char*)rb->buffer + head * rb->item_size, item, rb->item_size);
    atomic_fetch_add(&rb->count, 1);

    return 0;
}

// 无锁读取（单消费者）
int ring_buffer_pop(ring_buffer_t *rb, void *item) {
    size_t current_count = atomic_load(&rb->count);
    if (current_count == 0 || current_count >= rb->capacity) {
        return -1;
    }
    size_t tail = atomic_load(&rb->tail);
    size_t next_tail = (tail + 1) % rb->capacity;

    memcpy((char*)item, (char*)rb->buffer + tail * rb->item_size, rb->item_size);
    atomic_store(&rb->tail, next_tail);
    atomic_fetch_sub(&rb->count, 1);
    return 0;
}

// 异步写入函数
void log_write(const log_entry_t *entry) {
    // 快速路径：检查缓冲区
    if (!g_log_ctx.running || !g_log_ctx.buffer) {
        return;
    }

    // 尝试写入缓冲区（非阻塞）
    if (ring_buffer_push(g_log_ctx.buffer, entry) != 0) {
        // 缓冲区满，丢弃日志并统计
        atomic_fetch_add(&g_log_ctx.dropped_logs, 1);
        return;
    }

    // 通知写入线程
    sem_post(&g_log_ctx.write_sem);
    atomic_fetch_add(&g_log_ctx.total_logs, 1);
}