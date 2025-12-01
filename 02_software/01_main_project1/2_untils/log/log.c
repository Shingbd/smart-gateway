//
// Created by sky on 2025/11/28.
//

#include "../../01_inc/utils/log.h"
#include <stdlib.h>
#include <string.h>

// 全局日志上下文指针
log_context_t *g_log_ctx = NULL;

// 平台接口注册函数
int log_register_platform(const platform_interface_t *platform) {
    if (!platform) return -1;

    // 验证必要的接口函数是否存在
    if (!platform->thread.create || !platform->thread.join ||
        !platform->mutex.init || !platform->mutex.lock || !platform->mutex.unlock ||
        !platform->semaphore.init || !platform->semaphore.wait || !platform->semaphore.post ||
        !platform->time.get_time || !platform->memory.malloc || !platform->memory.free) {
        return -2;
    }

    // 如果上下文不存在，创建它
    if (!g_log_ctx) {
        g_log_ctx = (log_context_t*)platform->memory.malloc(sizeof(log_context_t));
        if (!g_log_ctx) return -3;
        memset(g_log_ctx, 0, sizeof(log_context_t));
    }

    g_log_ctx->platform = platform;
    return 0;
}



// 创建环形缓冲区
ring_buffer_t* ring_buffer_create(size_t capacity, size_t item_size) {
    if (!g_log_ctx || !g_log_ctx->platform) return NULL;

    ring_buffer_t *rb = (ring_buffer_t*)g_log_ctx->platform->memory.malloc(sizeof(ring_buffer_t));
    if (!rb) return NULL;

    rb->buffer = g_log_ctx->platform->memory.aligned_alloc(64, capacity * item_size); // 64字节对齐
    if (!rb->buffer) {
        g_log_ctx->platform->memory.free(rb);
        return NULL;
    }

    rb->capacity = capacity;
    rb->item_size = item_size;
    g_log_ctx->platform->atomic.store(&rb->head, 0);
    g_log_ctx->platform->atomic.store(&rb->tail, 0);
    g_log_ctx->platform->atomic.store(&rb->count, 0);

    return rb;
}

/************************不同输出目标实现*************************/
const char *log_level_to_string(log_level_t level) {
    switch (level) {
        case(LOG_LEVEL_TRACE):
            return "TRACE";
        case(LOG_LEVEL_DEBUG):
            return "DEBUG";
        case(LOG_LEVEL_ERROR):
            return "ERROR";
        case(LOG_LEVEL_FATAL):
            return "FATAL";
        case(LOG_LEVEL_INFO):
            return "INFO";
        case(LOG_LEVEL_WARN):
            return "WARN";
        default:
            return "UNKNOWN";

    }
}


// 控制台输出格式化
static void write_to_console(const log_entry_t *entry) {
    if (!g_log_ctx || !g_log_ctx->platform) return;

    // 格式化时间
    struct tm tm_info = {0};
    g_log_ctx->platform->time.time_to_tm(entry->timestamp / 1000000, &tm_info);

    // 输出到控制台
    printf("%04d-%02d-%02d %02d:%02d:%02d.%06lu [%lu] %s:%d %s: %s\n",
           tm_info.tm_year + 1900, tm_info.tm_mon + 1, tm_info.tm_mday,
           tm_info.tm_hour, tm_info.tm_min, tm_info.tm_sec,
           entry->timestamp % 1000000,
           entry->thread_id,
           entry->file, entry->line, entry->func,
           entry->message);
    fflush(stdout);//立即显示，不等缓冲区满
}

// 文件格式化
static int format_for_file(char *buffer, size_t buffer_size, const log_entry_t *entry) {
    if (!g_log_ctx || !g_log_ctx->platform) return -1;

    struct tm tm_info = {0};
    g_log_ctx->platform->time.time_to_tm(entry->timestamp / 1000000, &tm_info);

    return snprintf(buffer, buffer_size,
                   "%04d-%02d-%02d %02d:%02d:%02d.%06lu [%s] [%lu] %s:%d %s: %s\n",
                   tm_info.tm_year + 1900, tm_info.tm_mon + 1, tm_info.tm_mday,
                   tm_info.tm_hour, tm_info.tm_min, tm_info.tm_sec,
                   entry->timestamp % 1000000,
                   log_level_to_string(entry->level),
                   entry->thread_id,
                   entry->file, entry->line, entry->func,
                   entry->message);
}

// 日志文件轮转
static void rotate_log_file(log_context_t *ctx) {
    if (!ctx || !ctx->platform || !ctx->log_file) return;

    ctx->platform->file.close(ctx->log_file);

    // 移动旧文件
    char backup_name[512];
    for (int i = ctx->max_backup_count - 1; i > 0; i--) {
        snprintf(backup_name, sizeof(backup_name), "%s.%d",
                ctx->log_filename, i);

        char old_name[512];
        snprintf(old_name, sizeof(old_name), "%s.%d",
                ctx->log_filename, i - 1);

        ctx->platform->file.rename(old_name, backup_name);
    }

    // 移动当前文件
    snprintf(backup_name, sizeof(backup_name), "%s.1", ctx->log_filename);
    ctx->platform->file.rename(ctx->log_filename, backup_name);

    // 打开新文件
    ctx->log_file = ctx->platform->file.open(ctx->log_filename, "a");
}

// 批量文件写入
static void write_to_file(log_context_t *ctx, const log_entry_t *entry) {
    static char write_buffer[8192]; // 写入缓冲区
    static size_t buffer_pos = 0;

    if (!ctx || !ctx->platform) return;

    // 格式化日志条目
    int len = format_for_file(write_buffer + buffer_pos,
                              sizeof(write_buffer) - buffer_pos,
                              entry);

    if (len <= 0) return;

    buffer_pos += len;

    // 检查是否需要刷新到文件
    if (buffer_pos >= sizeof(write_buffer) * 0.8 ||
        entry->level >= LOG_LEVEL_ERROR) {

        ctx->platform->mutex.lock(&ctx->file_mutex);

        // 检查文件大小
        if (ctx->platform->file.tell(ctx->log_file) > ctx->max_file_size) {
            rotate_log_file(ctx);
        }

        // 写入文件
        ctx->platform->file.write(write_buffer, 1, buffer_pos, ctx->log_file);
        ctx->platform->file.flush(ctx->log_file);

        ctx->platform->mutex.unlock(&ctx->file_mutex);

        buffer_pos = 0;
        }
}


/************************不同输出目标实现*************************/

// 无锁写入（多生产者）
int ring_buffer_push(ring_buffer_t *rb, const void *item) {
    if (!g_log_ctx || !g_log_ctx->platform) return -1;

    size_t current_count = g_log_ctx->platform->atomic.load(&rb->count);

    // 检查缓冲区是否已满
    if (current_count >= rb->capacity) {
        return -1; // 缓冲区满
    }

    size_t head = g_log_ctx->platform->atomic.load(&rb->head);
    size_t next_head = (head + 1) % rb->capacity;

    // 相等则更新到next_head，不相等则更新到head
    if (!g_log_ctx->platform->atomic.compare_exchange_weak(&rb->head, &head, next_head)) {
        return -1; // CAS失败
    }

    // 复制数据到缓冲区
    memcpy((char*)rb->buffer + head * rb->item_size, item, rb->item_size);
    g_log_ctx->platform->atomic.fetch_add(&rb->count, 1);

    return 0;
}

// 无锁读取（单消费者）
int ring_buffer_pop(ring_buffer_t *rb, void *item) {
    if (!g_log_ctx || !g_log_ctx->platform) return -1;

    size_t current_count = g_log_ctx->platform->atomic.load(&rb->count);
    if (current_count == 0 || current_count >= rb->capacity) {
        return -1;
    }
    size_t tail = g_log_ctx->platform->atomic.load(&rb->tail);
    size_t next_tail = (tail + 1) % rb->capacity;

    memcpy((char*)item, (char*)rb->buffer + tail * rb->item_size, rb->item_size);
    g_log_ctx->platform->atomic.store(&rb->tail, next_tail);
    g_log_ctx->platform->atomic.fetch_add(&rb->count, -1);
    return 0;
}

// 异步写入函数
void log_write(const log_entry_t *entry) {
    if (!g_log_ctx || !g_log_ctx->platform) return;

    // 快速路径：检查缓冲区
    if (!g_log_ctx->running || !g_log_ctx->buffer) {
        return;
    }

    // 尝试写入缓冲区（非阻塞）
    if (ring_buffer_push(g_log_ctx->buffer, entry) != 0) {
        // 缓冲区满，丢弃日志并统计
        g_log_ctx->platform->atomic.fetch_add(&g_log_ctx->dropped_logs, 1);
        return;
    }

    // 通知写入线程
    g_log_ctx->platform->semaphore.post(&g_log_ctx->write_sem);
    g_log_ctx->platform->atomic.fetch_add(&g_log_ctx->total_logs, 1);
}

// 日志写入线程
static void* log_writer_thread(void *arg) {
    log_context_t *ctx = (log_context_t*)arg;
    log_entry_t entry;

    if (!ctx || !ctx->platform) return NULL;

    while (ctx->running) {
        // 等待日志条目
        if (ctx->platform->semaphore.wait(&ctx->write_sem) != 0) {
            continue;
        }

        // 批量处理日志（性能优化）
        int batch_count = 0;
        const int max_batch = 100;

        while (batch_count < max_batch &&
               ring_buffer_pop(ctx->buffer, &entry) == 0) {

            // 输出到不同目标
            if (ctx->output_mask & LOG_OUTPUT_CONSOLE) {
                write_to_console(&entry);
            }

            if (ctx->output_mask & LOG_OUTPUT_FILE && ctx->log_file) {
                write_to_file(ctx, &entry);
            }

            // if (ctx->output_mask & LOG_OUTPUT_SYSLOG) {
            //     write_to_syslog(ctx, &entry);
            // }

            batch_count++;
               }
    }

    return NULL;
}

// 系统清理
void log_system_cleanup(void) {
    if (!g_log_ctx || !g_log_ctx->platform) return;

    g_log_ctx->running = false;

    // 通知写入线程退出
    g_log_ctx->platform->semaphore.post(&g_log_ctx->write_sem);

    // 等待线程结束
    g_log_ctx->platform->thread.join(g_log_ctx->writer_thread);

    // 关闭文件
    if (g_log_ctx->log_file) {
        g_log_ctx->platform->file.close(g_log_ctx->log_file);
        g_log_ctx->log_file = NULL;
    }

    // 清理缓冲区
    if (g_log_ctx->buffer) {
        g_log_ctx->platform->memory.free(g_log_ctx->buffer->buffer);
        g_log_ctx->platform->memory.free(g_log_ctx->buffer);
        g_log_ctx->buffer = NULL;
    }

    // 销毁同步原语
    g_log_ctx->platform->mutex.destroy(&g_log_ctx->file_mutex);
    g_log_ctx->platform->semaphore.destroy(&g_log_ctx->write_sem);

    // 释放上下文
    g_log_ctx->platform->memory.free(g_log_ctx);
    g_log_ctx = NULL;
}

// 日志系统初始化
int log_system_init(const log_config_t *config) {
    if (!g_log_ctx || !g_log_ctx->platform) return -1;

    // 保存配置
    g_log_ctx->min_level = config->min_level;
    g_log_ctx->output_mask = config->output_mask;
    g_log_ctx->max_file_size = config->max_file_size;
    g_log_ctx->max_backup_count = config->max_backup_count;

    // 创建环形缓冲区
    g_log_ctx->buffer = ring_buffer_create(LOG_BUFFER_SIZE, sizeof(log_entry_t));
    if (!g_log_ctx->buffer) {
        return -1;
    }

    // 初始化文件输出
    if (config->output_mask & LOG_OUTPUT_FILE) {
        strncpy(g_log_ctx->log_filename, config->log_filename,
                sizeof(g_log_ctx->log_filename) - 1);
        g_log_ctx->log_file = g_log_ctx->platform->file.open(config->log_filename, "a");
        if (!g_log_ctx->log_file) {
            return -1;
        }

        // 设置行缓冲
        g_log_ctx->platform->file.setvbuf(g_log_ctx->log_file, NULL, _IOLBF, 0);
    }

    // // 初始化网络输出
    // if (config->output_mask & LOG_OUTPUT_SYSLOG) {
    //     strncpy(g_log_ctx.syslog_server, config->syslog_server,
    //             sizeof(g_log_ctx.syslog_server) - 1);
    //     g_log_ctx.syslog_port = config->syslog_port;
    // }

    // 初始化同步原语
    g_log_ctx->platform->mutex.init(&g_log_ctx->file_mutex);
    g_log_ctx->platform->semaphore.init(&g_log_ctx->write_sem, 0);

    // 启动写入线程
    g_log_ctx->running = true;
    if (g_log_ctx->platform->thread.create(&g_log_ctx->writer_thread,
                                          log_writer_thread, g_log_ctx) != 0) {
        log_system_cleanup();
        return -1;
    }

    // 设置线程名称
    g_log_ctx->platform->thread.set_name(g_log_ctx->writer_thread, "log_writer");

    return 0;
}