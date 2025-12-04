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
    LOG_LEVEL_TRACE = 0,    // 跟踪信息
    LOG_LEVEL_DEBUG,        // 调试信息
    LOG_LEVEL_INFO,         // 一般信息
    LOG_LEVEL_WARN,         // 警告信息
    LOG_LEVEL_ERROR,        // 错误信息
    LOG_LEVEL_FATAL,        // 致命错误
    LOG_LEVEL_MAX
} log_level_t;

// 日志输出目标
typedef enum {
    LOG_OUTPUT_CONSOLE = 1,  // 控制台输出
    LOG_OUTPUT_FILE = 2,     // 文件输出
    LOG_OUTPUT_SYSLOG = 4,   // 系统日志
    LOG_OUTPUT_NETWORK = 8,  // 网络输出
    LOG_OUTPUT_ALL = 15
} log_output_t;

// 环形缓冲区结构
typedef struct {
    void *buffer;              // 缓冲区内存
    size_t capacity;           // 缓冲区容量
    size_t item_size;          // 单个条目大小
    volatile uint32_t head;    // 写入位置
    volatile uint32_t tail;    // 读取位置
    volatile uint32_t count;   // 当前条目数
} ring_buffer_t;


// 日志条目结构
typedef struct {
    uint64_t timestamp;      // 时间戳（微秒）
    uint32_t thread_id;      // 线程ID
    log_level_t level;       // 日志级别
    const char *file;        // 文件名
    int line;                // 行号
    const char *func;        // 函数名
    char message[LOG_MAX_MSG_LEN]; // 日志消息
    size_t message_len;      // 消息长度
} log_entry_t;

// 日志上下文
typedef struct {
    const platform_interface_t *platform; // 平台接口

    log_level_t min_level;    // 最小日志级别
    uint32_t output_mask;     // 输出掩码

    // 缓冲区管理
    ring_buffer_t *buffer;    // 环形缓冲区
    size_t buffer_size;        // 缓冲区大小

    // 文件输出
    file_handle_t log_file;    // 日志文件句柄
    char log_filename[256];   // 日志文件名
    size_t max_file_size;     // 最大文件大小
    int max_backup_count;     // 最大备份数量

    // 文件写入缓冲区
    char file_write_buffer[2560]; // 文件写入缓冲区
    size_t file_buffer_pos;       // 缓冲区当前位置

    // 网络输出
    char syslog_server[64];   // 远程日志服务器
    uint16_t syslog_port;      // 服务器端口

    // 异步写入
    thread_handle_t writer_thread; // 写入线程
    mutex_handle_t file_mutex;     // 文件互斥锁
    sem_t write_sem;               // 写入信号量
    bool running;          // 运行标志

    // 性能统计
    volatile uint32_t total_logs;      // 总日志数量
    volatile uint32_t dropped_logs;     // 丢弃日志数量
    uint64_t bytes_written;    // 写入字节数
} log_context_t;

// 日志配置
typedef struct {
    log_level_t min_level;     // 最小日志级别
    uint32_t output_mask;      // 输出掩码
    size_t buffer_size;         // 缓冲区大小

    // 文件配置
    char log_filename[256];    // 日志文件名
    size_t max_file_size;      // 最大文件大小
    int max_backup_count;      // 最大备份数量

    // 网络配置
    char syslog_server[64];    // 远程日志服务器
    uint16_t syslog_port;      // 服务器端口

    // 性能配置
    int writer_thread_priority; // 写入线程优先级
    size_t batch_size;         // 批处理大小
} log_config_t;

// 默认配置
static const log_config_t default_log_config = {
    .min_level = LOG_LEVEL_INFO,
    .output_mask = LOG_OUTPUT_CONSOLE | LOG_OUTPUT_FILE,
    .buffer_size = LOG_BUFFER_SIZE,
    .log_filename = "gateway.log",
    .max_file_size = 10 * 1024 * 1024, // 10MB
    .max_backup_count = 5,
    .syslog_server = "127.0.0.1",
    .syslog_port = 514,
    .writer_thread_priority = 0,
    .batch_size = 100
};

ring_buffer_t* ring_buffer_create(size_t capacity, size_t item_size);
int ring_buffer_push(ring_buffer_t *rb, const void *item);
int ring_buffer_pop(ring_buffer_t *rb, void *item);
void log_write(const log_entry_t *entry);

/******************************日志核心API*********************/
// 全局日志上下文声明（在外部初始化）
extern log_context_t *g_log_ctx;

// 平台接口注册函数
int log_register_platform(const platform_interface_t *platform);

// 日志系统初始化和清理函数
int log_system_init(const log_config_t *config ,pthread_t log_tid);
void log_system_cleanup(void);
void log_flush_buffer(void);

// 日志格式化（高性能版本）
static inline int format_log_entry(log_entry_t *entry, const char *fmt, va_list args) {
    if (!g_log_ctx || !g_log_ctx->platform) return -1;

    // 获取当前时间（高精度）
    platform_time_t time;
    g_log_ctx->platform->time.get_time(&time);
    entry->timestamp = time.seconds * 1000000 + time.microseconds;

    // 获取线程ID
    entry->thread_id = g_log_ctx->platform->thread.get_id();

    // 格式化消息
    int written = vsnprintf(entry->message, LOG_MAX_MSG_LEN - 1, fmt, args);
    entry->message_len = (written > 0) ? written : 0;
    entry->message[LOG_MAX_MSG_LEN - 1] = '\0';

    return entry->message_len;
}




/**********************日志核心API*********************************/
// 快速日志宏（面试重点）
// Simple macro that always works - use a helper function
#define LOG_WRITE(level1, fmt, ...) do { \
    if (g_log_ctx && level1 >= g_log_ctx->min_level) { \
        log_write_formatted(level1, __FILE__, __LINE__, __FUNCTION__, fmt, ##__VA_ARGS__); \
    } \
} while(0)

// Helper function declaration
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




    // 便捷宏定义
#define LOG_TRACE(fmt, ...) LOG_WRITE(LOG_LEVEL_TRACE, fmt, ##__VA_ARGS__)
#define LOG_DEBUG(fmt, ...) LOG_WRITE(LOG_LEVEL_DEBUG, fmt, ##__VA_ARGS__)
#define LOG_INFO(fmt, ...)  LOG_WRITE(LOG_LEVEL_INFO,  fmt, ##__VA_ARGS__)
#define LOG_WARN(fmt, ...)  LOG_WRITE(LOG_LEVEL_WARN,  fmt, ##__VA_ARGS__)
#define LOG_ERROR(fmt, ...) LOG_WRITE(LOG_LEVEL_ERROR, fmt, ##__VA_ARGS__)
#define LOG_FATAL(fmt, ...) LOG_WRITE(LOG_LEVEL_FATAL, fmt, ##__VA_ARGS__)


 

#endif //HOME_GATWAY_LOG_H