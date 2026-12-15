//
// Created by sky on 2025/11/28.
//

#ifndef HOME_GATWAY_LOG_H
#define HOME_GATWAY_LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#include <string.h>
#include <pthread.h>
#include <semaphore.h>

// 前向声明类型
typedef unsigned long thread_handle_t;
typedef void* mutex_handle_t;
typedef void* sem_handle_t;
typedef void* file_handle_t;
typedef void* thread_func_t(void*);
typedef uint32_t thread_id_t;

typedef struct {
    uint64_t seconds;
    uint64_t microseconds;
} platform_time_t;

// 平台抽象层接口定义
typedef struct {
    // 线程接口
    struct {
        int (*create)(thread_handle_t *thread, thread_func_t func, void *arg);
        int (*join)(thread_handle_t thread);
        void (*set_name)(thread_handle_t thread, const char *name);
        thread_id_t (*get_id)(void);
        void (*exit)(void *retval);
    } thread;

    // 互斥锁接口
    struct {
        int (*init)(mutex_handle_t *mutex);
        int (*lock)(mutex_handle_t mutex);
        int (*unlock)(mutex_handle_t mutex);
        int (*destroy)(mutex_handle_t mutex);
    } mutex;

    // 信号量接口
    struct {
        int (*init)(sem_handle_t *sem, unsigned int value);
        int (*wait)(sem_handle_t sem);
        int (*post)(sem_handle_t sem);
        int (*destroy)(sem_handle_t sem);
    } semaphore;

    // 时间接口
    struct {
        int (*get_time)(platform_time_t *time);
        void (*time_to_tm)(uint64_t seconds, struct tm *tm);
    } time;

    // 内存管理接口
    struct {
        void* (*malloc)(size_t size);
        void* (*aligned_alloc)(size_t alignment, size_t size);
        void (*free)(void *ptr);
    } memory;

    // 文件操作接口
    struct {
        file_handle_t (*open)(const char *filename, const char *mode);
        int (*close)(file_handle_t file);
        size_t (*write)(const void *ptr, size_t size, size_t count, file_handle_t file);
        int (*flush)(file_handle_t file);
        long (*tell)(file_handle_t file);
        int (*rename)(const char *oldname, const char *newname);
        int (*setvbuf)(file_handle_t file, char *buffer, int mode, size_t size);
    } file;

    // 原子操作接口
    struct {
        uint32_t (*load)(volatile uint32_t *ptr);
        void (*store)(volatile uint32_t *ptr, uint32_t val);
        uint32_t (*fetch_add)(volatile uint32_t *ptr, uint32_t val);
        bool (*compare_exchange_weak)(volatile uint32_t *ptr, uint32_t *expected, uint32_t desired);
    } atomic;

} platform_interface_t;

#define LOG_MAX_MSG_LEN 128
#define LOG_BUFFER_SIZE 4096

// 日志等级
typedef enum {
    LOG_LEVEL_TRACE = 0,
    LOG_LEVEL_DEBUG,
    LOG_LEVEL_INFO,
    LOG_LEVEL_WARN,
    LOG_LEVEL_ERROR,
    LOG_LEVEL_FATAL,
    LOG_LEVEL_MAX
} log_level_t;

// 日志输出目标
typedef enum {
    LOG_OUTPUT_CONSOLE = 1,
    LOG_OUTPUT_FILE = 2,
    LOG_OUTPUT_SYSLOG = 4,
    LOG_OUTPUT_NETWORK = 8,
    LOG_OUTPUT_ALL = 15
} log_output_t;

// 环形缓冲区结构
typedef struct {
    void *buffer;
    size_t capacity;
    size_t item_size;
    volatile uint32_t head;
    volatile uint32_t tail;
    volatile uint32_t count;
} ring_buffer_t;

// 日志条目结构
typedef struct {
    uint64_t timestamp;
    uint32_t thread_id;
    log_level_t level;
    const char *file;
    int line;
    const char *func;
    char message[LOG_MAX_MSG_LEN];
    size_t message_len;
} log_entry_t;

// 日志上下文
typedef struct {
    const platform_interface_t *platform;
    log_level_t min_level;
    uint32_t output_mask;
    ring_buffer_t *buffer;
    size_t buffer_size;
    file_handle_t log_file;
    char log_filename[256];
    size_t max_file_size;
    int max_backup_count;
    char file_write_buffer[2560];
    size_t file_buffer_pos;
    char syslog_server[64];
    uint16_t syslog_port;
    thread_handle_t writer_thread;
    pthread_mutex_t file_mutex;
    sem_t write_sem;
    bool running;
    bool writer_created;
    volatile _Atomic uint32_t total_logs;
    volatile _Atomic uint32_t consumed_logs;
    volatile _Atomic uint32_t dropped_logs;
    uint64_t bytes_written;
} log_context_t;

// 日志配置
typedef struct {
    log_level_t min_level;
    uint32_t output_mask;
    size_t buffer_size;
    char log_filename[256];
    size_t max_file_size;
    int max_backup_count;
    char syslog_server[64];
    uint16_t syslog_port;
    int writer_thread_priority;
    size_t batch_size;
} log_config_t;

// 默认配置
static const log_config_t default_log_config = {
    .min_level = LOG_LEVEL_INFO,
    .output_mask = LOG_OUTPUT_CONSOLE | LOG_OUTPUT_FILE,
    .buffer_size = LOG_BUFFER_SIZE,
    .log_filename = "gateway.log",
    .max_file_size = 10 * 1024 * 1024,
    .max_backup_count = 5,
    .syslog_server = "127.0.0.1",
    .syslog_port = 514,
    .writer_thread_priority = 0,
    .batch_size = 100
};

void write_to_console(const log_entry_t *entry);
const char* log_level_to_string(log_level_t level);

ring_buffer_t* ring_buffer_create(size_t capacity, size_t item_size);
int ring_buffer_push(ring_buffer_t *rb, const void *item);
int ring_buffer_pop(ring_buffer_t *rb, void *item);
void log_write(const log_entry_t *entry);
void write_to_console(const log_entry_t *entry);

extern log_context_t *g_log_ctx;

int log_register_platform(const platform_interface_t *platform);
int log_system_init(const log_config_t *config ,pthread_t log_tid);
void log_system_cleanup(void);
void log_flush_buffer(void);

static inline int format_log_entry(log_entry_t *entry, const char *fmt, va_list args) {
    if (!g_log_ctx || !g_log_ctx->platform) return -1;

    platform_time_t time;
    g_log_ctx->platform->time.get_time(&time);
    entry->timestamp = time.seconds * 1000000 + time.microseconds;

    entry->thread_id = g_log_ctx->platform->thread.get_id();

    int written = vsnprintf(entry->message, LOG_MAX_MSG_LEN - 1, fmt, args);
    entry->message_len = (written > 0) ? written : 0;
    entry->message[LOG_MAX_MSG_LEN - 1] = '\0';

    return entry->message_len;
}

#define LOG_WRITE(level1, fmt, ...) do { \
    if (g_log_ctx && level1 >= g_log_ctx->min_level) { \
        log_write_formatted(level1, __FILE__, __LINE__, __FUNCTION__, fmt, ##__VA_ARGS__); \
    } \
} while(0)

static inline void log_write_formatted(int level, const char* file, int line,
                                      const char* func, const char* fmt, ...) {
    log_entry_t entry = {
        .level = level,
        .file = file,
        .line = line,
        .func = func
    };

    va_list args;
    va_start(args, fmt);
    format_log_entry(&entry, fmt, args);
    va_end(args);

    log_write(&entry);
}

#define LOG_TRACE(fmt, ...) LOG_WRITE(LOG_LEVEL_TRACE, fmt, ##__VA_ARGS__)
#define LOG_DEBUG(fmt, ...) LOG_WRITE(LOG_LEVEL_DEBUG, fmt, ##__VA_ARGS__)
#define LOG_INFO(fmt, ...)  LOG_WRITE(LOG_LEVEL_INFO,  fmt, ##__VA_ARGS__)
#define LOG_WARN(fmt, ...)  LOG_WRITE(LOG_LEVEL_WARN,  fmt, ##__VA_ARGS__)
#define LOG_ERROR(fmt, ...) LOG_WRITE(LOG_LEVEL_ERROR, fmt, ##__VA_ARGS__)
#define LOG_FATAL(fmt, ...) LOG_WRITE(LOG_LEVEL_FATAL, fmt, ##__VA_ARGS__)

#endif //HOME_GATWAY_LOG_H