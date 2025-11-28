//
// Created by sky on 2025/11/28.
//

#ifndef HOME_GATWAY_LOG_H
#define HOME_GATWAY_LOG_H


#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <bits/pthreadtypes.h>
#include <stdarg.h>

#define LOG_MAX_MSG_LEN 128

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
    atomic_size_t head;        // 写入位置
    atomic_size_t tail;        // 读取位置
    atomic_size_t count;       // 当前条目数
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
    log_level_t min_level;    // 最小日志级别
    uint32_t output_mask;     // 输出掩码

    // 缓冲区管理
    ring_buffer_t *buffer;    // 环形缓冲区
    size_t buffer_size;        // 缓冲区大小

    // 文件输出
    FILE *log_file;           // 日志文件句柄
    char log_filename[256];   // 日志文件名
    size_t max_file_size;     // 最大文件大小
    int max_backup_count;     // 最大备份数量

    // 网络输出
    char syslog_server[64];   // 远程日志服务器
    uint16_t syslog_port;      // 服务器端口

    // 异步写入
    pthread_t writer_thread;   // 写入线程
    pthread_mutex_t file_mutex; // 文件互斥锁
    sem_t write_sem;          // 写入信号量
    volatile bool running;     // 运行标志

    // 性能统计
    uint64_t total_logs;      // 总日志数量
    uint64_t dropped_logs;     // 丢弃日志数量
    uint64_t bytes_written;    // 写入字节数
} log_context_t;

ring_buffer_t* ring_buffer_create(size_t capacity, size_t item_size);
int ring_buffer_push(ring_buffer_t *rb, const void *item);
int ring_buffer_pop(ring_buffer_t *rb, void *item);
void log_write(const log_entry_t *entry);

/******************************日志核心API*********************/
// 全局日志上下文
static log_context_t g_log_ctx = {0};

// 日志格式化（高性能版本）
static inline int format_log_entry(log_entry_t *entry, const char *fmt, va_list args) {
    // 获取当前时间（高精度）
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    entry->timestamp = (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;

    // 获取线程ID
    entry->thread_id = (uint32_t)pthread_self();

    // 格式化消息
    int written = vsnprintf(entry->message, LOG_MAX_MSG_LEN - 1, fmt, args);
    entry->message_len = (written > 0) ? written : 0;
    entry->message[LOG_MAX_MSG_LEN - 1] = '\0';

    return entry->message_len;
}

// 快速日志宏（面试重点）
#define LOG_WRITE(level, fmt, ...) do { \
    if (level >= g_log_ctx.min_level) { \
        log_entry_t entry = { \
            .level = level, \
            .file = __FILE__, \
            .line = __LINE__, \
            .func = __FUNCTION__ \
        }; \
        va_list args; \
        va_start(args, fmt); \
        format_log_entry(&entry, fmt, args); \
        va_end(args); \
        log_write(&entry); \
    } \
} while(0)

    // 便捷宏定义
#define LOG_TRACE(fmt, ...) LOG_WRITE(LOG_LEVEL_TRACE, fmt, ##__VA_ARGS__)
#define LOG_DEBUG(fmt, ...) LOG_WRITE(LOG_LEVEL_DEBUG, fmt, ##__VA_ARGS__)
#define LOG_INFO(fmt, ...)  LOG_WRITE(LOG_LEVEL_INFO,  fmt, ##__VA_ARGS__)
#define LOG_WARN(fmt, ...)  LOG_WRITE(LOG_LEVEL_WARN,  fmt, ##__VA_ARGS__)
#define LOG_ERROR(fmt, ...) LOG_WRITE(LOG_LEVEL_ERROR, fmt, ##__VA_ARGS__)
#define LOG_FATAL(fmt, ...) LOG_WRITE(LOG_LEVEL_FATAL, fmt, ##__VA_ARGS__)




#endif //HOME_GATWAY_LOG_H