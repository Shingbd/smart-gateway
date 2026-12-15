//
// Created by sky on 2025/11/28.
//

#include "log.h"
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <semaphore.h>

log_context_t *g_log_ctx = NULL;

int log_register_platform(const platform_interface_t *platform) {
    if (!platform) return -1;

    if (!platform->thread.create || !platform->thread.join ||
        !platform->mutex.init || !platform->mutex.lock || !platform->mutex.unlock ||
        !platform->semaphore.init || !platform->semaphore.wait || !platform->semaphore.post ||
        !platform->time.get_time || !platform->memory.malloc || !platform->memory.free) {
        return -2;
    }

    if (!g_log_ctx) {
        g_log_ctx = (log_context_t*)platform->memory.malloc(sizeof(log_context_t));
        if (!g_log_ctx) return -3;
        memset(g_log_ctx, 0, sizeof(log_context_t));
    }

    g_log_ctx->platform = platform;
    return 0;
}

ring_buffer_t* ring_buffer_create(size_t capacity, size_t item_size) {
    if (!g_log_ctx || !g_log_ctx->platform) return NULL;

    ring_buffer_t *rb = (ring_buffer_t*)g_log_ctx->platform->memory.malloc(sizeof(ring_buffer_t));
    if (!rb) return NULL;

    rb->buffer = g_log_ctx->platform->memory.aligned_alloc(64, capacity * item_size);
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

void write_to_console(const log_entry_t *entry) {
    if (!g_log_ctx || !g_log_ctx->platform) return;

    struct tm tm_info = {0};
    g_log_ctx->platform->time.time_to_tm(entry->timestamp / 1000000, &tm_info);

    printf("%04d-%02d-%02d %02d:%02d:%02d.%06lu [%u] %s:%d %s: %s\n",
           tm_info.tm_year + 1900, tm_info.tm_mon + 1, tm_info.tm_mday,
           tm_info.tm_hour, tm_info.tm_min, tm_info.tm_sec,
           entry->timestamp % 1000000,
           (unsigned int)entry->thread_id,
           entry->file, entry->line, entry->func,
           entry->message);
    fflush(stdout);
}

static int format_for_file(char *buffer, size_t buffer_size, const log_entry_t *entry) {
    if (!g_log_ctx || !g_log_ctx->platform) return -1;

    struct tm tm_info = {0};
    g_log_ctx->platform->time.time_to_tm(entry->timestamp / 1000000, &tm_info);

    return snprintf(buffer, buffer_size,
                   "%04d-%02d-%02d %02d:%02d:%02d.%06lu [%s] [%u] %s:%d %s: %s\n",
                   tm_info.tm_year + 1900, tm_info.tm_mon + 1, tm_info.tm_mday,
                   tm_info.tm_hour, tm_info.tm_min, tm_info.tm_sec,
                   entry->timestamp % 1000000,
                   log_level_to_string(entry->level),
                   (unsigned int)entry->thread_id,
                   entry->file, entry->line, entry->func,
                   entry->message);
}

static void rotate_log_file(log_context_t *ctx) {
    if (!ctx || !ctx->platform || !ctx->log_file) return;

    ctx->platform->file.close(ctx->log_file);

    char backup_name[512];
    for (int i = ctx->max_backup_count - 1; i > 0; i--) {
        snprintf(backup_name, sizeof(backup_name), "%s.%d",
                ctx->log_filename, i);

        char old_name[512];
        snprintf(old_name, sizeof(old_name), "%s.%d",
                ctx->log_filename, i - 1);

        ctx->platform->file.rename(old_name, backup_name);
    }

    snprintf(backup_name, sizeof(backup_name), "%s.1", ctx->log_filename);
    ctx->platform->file.rename(ctx->log_filename, backup_name);

    ctx->log_file = ctx->platform->file.open(ctx->log_filename, "a");
}

static void write_to_file(log_context_t *ctx, const log_entry_t *entry) {
    if (!ctx || !ctx->platform) return;

    int len = format_for_file(ctx->file_write_buffer + ctx->file_buffer_pos,
                              sizeof(ctx->file_write_buffer) - ctx->file_buffer_pos,
                              entry);

    if (len <= 0) return;

    ctx->file_buffer_pos += len;

    if (ctx->file_buffer_pos >= sizeof(ctx->file_write_buffer) * 0.8 ||
        entry->level >= LOG_LEVEL_ERROR) {

        pthread_mutex_lock(&ctx->file_mutex);

        if ((size_t)ctx->platform->file.tell(ctx->log_file) > ctx->max_file_size) {
            rotate_log_file(ctx);
        }

        ctx->platform->file.write(ctx->file_write_buffer, 1, ctx->file_buffer_pos, ctx->log_file);
        ctx->platform->file.flush(ctx->log_file);

        pthread_mutex_unlock(&ctx->file_mutex);

        ctx->file_buffer_pos = 0;
        }
}

static void flush_file_buffer(log_context_t *ctx) {
    if (!ctx || !ctx->platform || ctx->file_buffer_pos == 0) return;

    pthread_mutex_lock(&ctx->file_mutex);

    if ((size_t)ctx->platform->file.tell(ctx->log_file) > ctx->max_file_size) {
        rotate_log_file(ctx);
    }

    ctx->platform->file.write(ctx->file_write_buffer, 1, ctx->file_buffer_pos, ctx->log_file);
    ctx->platform->file.flush(ctx->log_file);

    pthread_mutex_unlock(&ctx->file_mutex);

    ctx->file_buffer_pos = 0;
}

void log_flush_buffer(void) {
    if (!g_log_ctx || !g_log_ctx->platform || !g_log_ctx->buffer) return;

    log_entry_t entry;

    while (ring_buffer_pop(g_log_ctx->buffer, &entry) == 0) {

        if (g_log_ctx->output_mask & LOG_OUTPUT_CONSOLE) {
            write_to_console(&entry);
        }

        if (g_log_ctx->output_mask & LOG_OUTPUT_FILE && g_log_ctx->log_file) {
            write_to_file(g_log_ctx, &entry);
        }
    }

    if (g_log_ctx->output_mask & LOG_OUTPUT_FILE && g_log_ctx->log_file) {
        flush_file_buffer(g_log_ctx);
    }
}

int ring_buffer_push(ring_buffer_t *rb, const void *item) {
    if (!g_log_ctx || !g_log_ctx->platform) return -1;

    uint32_t current_count = g_log_ctx->platform->atomic.load(&rb->count);

    if (current_count >= (uint32_t)rb->capacity) {
        return -1;
    }

    uint32_t head = g_log_ctx->platform->atomic.load(&rb->head);
    uint32_t next_head = (head + 1) % (uint32_t)rb->capacity;

    if (!g_log_ctx->platform->atomic.compare_exchange_weak(&rb->head, &head, next_head)) {
        return -1;
    }

    memcpy((char*)rb->buffer + head * rb->item_size, item, rb->item_size);
    g_log_ctx->platform->atomic.fetch_add(&rb->count, 1);

    return 0;
}

int ring_buffer_pop(ring_buffer_t *rb, void *item) {
    if (!g_log_ctx || !g_log_ctx->platform || !rb || !item) return -1;

    for (int attempt = 0; attempt < 3; attempt++) {
        uint32_t count = g_log_ctx->platform->atomic.load(&rb->count);
        if (count == 0 || count >= (uint32_t)rb->capacity) return -1;

        uint32_t tail = g_log_ctx->platform->atomic.load(&rb->tail);
        uint32_t next_tail = (tail + 1) % (uint32_t)rb->capacity;

        if (!g_log_ctx->platform->atomic.compare_exchange_weak(&rb->tail, &tail, next_tail)) {
            continue;
        }

        if (!rb->buffer || rb->item_size == 0) return -1;

        size_t buffer_offset = tail * rb->item_size;
        char *src_ptr = (char*)rb->buffer + buffer_offset;
        char *dst_ptr = (char*)item;

        if (buffer_offset + rb->item_size > rb->capacity * rb->item_size) return -1;

        memcpy(dst_ptr, src_ptr, rb->item_size);
        g_log_ctx->platform->atomic.fetch_sub(&rb->count, 1);
        return 0;
    }
    return -1;
}

void log_write(const log_entry_t *entry) {
    if (!g_log_ctx->running || !g_log_ctx->buffer) {
        return;
    }

    if (ring_buffer_push(g_log_ctx->buffer, entry) != 0) {
        atomic_fetch_add(&g_log_ctx->dropped_logs, 1);
        return;
    }

    g_log_ctx->platform->semaphore.post((sem_handle_t*)&g_log_ctx->write_sem);
    atomic_fetch_add(&g_log_ctx->total_logs, 1);
}

static void* log_writer_thread(void *arg) {
    log_context_t *ctx = g_log_ctx;
    log_entry_t entry;

    if (!ctx || !ctx->platform) return NULL;

    while (ctx->running) {
        if (ctx->platform->semaphore.wait((sem_handle_t*)&ctx->write_sem) != 0) {
            continue;
        }

        int batch_count = 0;
        const int max_batch = 100;

        while (batch_count < max_batch &&
               ring_buffer_pop(ctx->buffer, &entry) == 0) {

            if (ctx->output_mask & LOG_OUTPUT_CONSOLE) {
                write_to_console(&entry);
            }

            if (ctx->output_mask & LOG_OUTPUT_FILE && ctx->log_file) {
                write_to_file(ctx, &entry);
            }

            batch_count++;
            atomic_fetch_add(&ctx->consumed_logs, 1);
            }
    }

    return NULL;
}

void log_system_cleanup(void) {
    if (!g_log_ctx || !g_log_ctx->platform) return;

    g_log_ctx->running = false;

    if (g_log_ctx->writer_created) {
        g_log_ctx->platform->semaphore.post((sem_handle_t*)&g_log_ctx->write_sem);
        g_log_ctx->platform->thread.join(g_log_ctx->writer_thread);
    }

    log_flush_buffer();

    if (g_log_ctx->log_file) {
        g_log_ctx->platform->file.close(g_log_ctx->log_file);
        g_log_ctx->log_file = NULL;
    }

    if (g_log_ctx->buffer) {
        g_log_ctx->platform->memory.free(g_log_ctx->buffer->buffer);
        g_log_ctx->platform->memory.free(g_log_ctx->buffer);
        g_log_ctx->buffer = NULL;
    }

    pthread_mutex_destroy(&g_log_ctx->file_mutex);
    g_log_ctx->platform->semaphore.destroy((sem_handle_t*)&g_log_ctx->write_sem);

    g_log_ctx->platform->memory.free(g_log_ctx);
    g_log_ctx = NULL;
}

int log_system_init(const log_config_t *config ,pthread_t log_tid) {
    if (!g_log_ctx || !g_log_ctx->platform) return -1;

    g_log_ctx->min_level = config->min_level;
    g_log_ctx->output_mask = config->output_mask;
    g_log_ctx->max_file_size = config->max_file_size;
    g_log_ctx->max_backup_count = config->max_backup_count;
    g_log_ctx->file_buffer_pos = 0;

    g_log_ctx->writer_thread = (thread_handle_t)log_tid;

    g_log_ctx->buffer = ring_buffer_create(config->buffer_size, sizeof(log_entry_t));
    if (!g_log_ctx->buffer) {
        return -1;
    }

    if (config->output_mask & LOG_OUTPUT_FILE) {
        strncpy(g_log_ctx->log_filename, config->log_filename,
                sizeof(g_log_ctx->log_filename) - 1);
        g_log_ctx->log_filename[sizeof(g_log_ctx->log_filename) - 1] = '\0';
        g_log_ctx->log_file = g_log_ctx->platform->file.open(config->log_filename, "a");
        if (!g_log_ctx->log_file) {
            return -1;
        }

        g_log_ctx->platform->file.setvbuf(g_log_ctx->log_file, NULL, _IOLBF, 0);
    }

    if (config->output_mask & LOG_OUTPUT_SYSLOG) {
        strncpy(g_log_ctx->syslog_server, config->syslog_server,
                sizeof(g_log_ctx->syslog_server) - 1);
        g_log_ctx->syslog_server[sizeof(g_log_ctx->syslog_server) - 1] = '\0';
        g_log_ctx->syslog_port = config->syslog_port;
    }

    pthread_mutex_init(&g_log_ctx->file_mutex, NULL);
    g_log_ctx->platform->semaphore.init((sem_handle_t*)&g_log_ctx->write_sem, 0);

    g_log_ctx->running = true;
    g_log_ctx->writer_created = false;
    if(g_log_ctx->buffer && g_log_ctx->output_mask != 0){
        if (g_log_ctx->platform->thread.create(&g_log_ctx->writer_thread,
                                              log_writer_thread, g_log_ctx) == 0) {
            g_log_ctx->writer_created = true;
        } else {
            fprintf(stderr, "ERROR: Failed to create log writer thread\n");
            g_log_ctx->running = false;
        }
    }

    return 0;
}