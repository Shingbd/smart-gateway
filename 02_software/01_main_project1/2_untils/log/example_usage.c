//
// Created by sky on 2025/12/01.
// 高性能日志组件使用示例

#include <stdio.h>
#include <unistd.h>
#include <signal.h>
#include <stdlib.h>
#include "../2_untils/log/log.h"
#include "../2_untils/log/platform_linux.h"

// 全局日志配置
static volatile bool g_running = true;

// 信号处理函数
void signal_handler(int sig) {
    printf("\nReceived signal %d, shutting down...\n", sig);
    g_running = false;
}

// 模拟设备管理器
typedef struct {
    char name[64];
    int id;
    bool online;
} device_t;

typedef struct {
    device_t *devices;
    int device_count;
    bool running;
} device_manager_t;

// 设备监控线程 - 展示多线程环境下的日志使用
void* device_monitor_thread(void *arg) {
    device_manager_t *manager = (device_manager_t*)arg;

    LOG_INFO("Device monitor thread started (tid: %lu)",
             (unsigned long)pthread_self());

    int monitor_count = 0;
    while (manager->running && g_running) {
        // 检查设备状态
        for (int i = 0; i < manager->device_count; i++) {
            device_t *device = &manager->devices[i];

            // 模拟设备状态检查
            bool was_online = device->online;
            device->online = (monitor_count % 10 != 0); // 模拟偶尔离线

            if (was_online != device->online) {
                if (device->online) {
                    LOG_INFO("Device %s (ID:%d) came back online",
                            device->name, device->id);
                } else {
                    LOG_WARN("Device %s (ID:%d) went offline",
                            device->name, device->id);
                }
            }

            // 记录设备健康状态（调试级别）
            LOG_TRACE("Device %s health check passed", device->name);
        }

        monitor_count++;
        if (monitor_count % 50 == 0) {
            LOG_DEBUG("Monitor cycle %d completed, checked %d devices",
                     monitor_count, manager->device_count);
        }

        usleep(100000); // 100ms
    }

    LOG_INFO("Device monitor thread exiting after %d cycles", monitor_count);
    return NULL;
}

// Modbus设备初始化示例
int modbus_device_init(device_t *device) {
    LOG_INFO("Initializing Modbus device: %s (ID:%d)", device->name, device->id);

    // 模拟设备连接
    if (device->id % 5 == 0) {
        LOG_ERROR("Failed to connect to device %s: Connection timeout", device->name);
        return -1;
    }

    LOG_DEBUG("Device %s connected successfully", device->name);

    // 模拟读取设备状态
    uint16_t status = 0x1234 + device->id;
    LOG_TRACE("Device %s status: 0x%04X", device->name, status);

    // 模拟设备配置
    if (device->id > 10) {
        LOG_WARN("Device %s has high ID (%d), may need special configuration",
                device->name, device->id);
    }

    device->online = true;
    LOG_INFO("Device %s initialization completed successfully", device->name);

    return 0;
}

// 性能测试函数
void log_performance_test(void) {
    const int test_count = 10000;
    struct timespec start, end;

    LOG_INFO("Starting log performance test with %d entries", test_count);

    clock_gettime(CLOCK_MONOTONIC, &start);

    // 高频日志写入测试
    for (int i = 0; i < test_count; i++) {
        if (i % 1000 == 0) {
            LOG_INFO("Performance test progress: %d/%d (%.1f%%)",
                    i, test_count, (float)i * 100.0 / test_count);
        } else if (i % 100 == 0) {
            LOG_DEBUG("Performance test entry %d: Testing high-frequency logging", i);
        } else {
            LOG_TRACE("Performance test entry %d: This is a test log message", i);
        }
    }

    clock_gettime(CLOCK_MONOTONIC, &end);

    uint64_t elapsed_us = (end.tv_sec - start.tv_sec) * 1000000 +
                         (end.tv_nsec - start.tv_nsec) / 1000;

    LOG_INFO("Log performance test completed:");
    LOG_INFO("  Total entries: %d", test_count);
    LOG_INFO("  Total time: %lu us", elapsed_us);
    LOG_INFO("  Throughput: %.2f logs/sec",
            (double)test_count * 1000000.0 / elapsed_us);
    LOG_INFO("  Average latency: %.2f us/log",
            (double)elapsed_us / test_count);
}

// 内存监控函数
void log_memory_monitor(void) {
    FILE *status_file = fopen("/proc/self/status", "r");
    if (!status_file) {
        LOG_WARN("Cannot open /proc/self/status for memory monitoring");
        return;
    }

    char line[256];
    while (fgets(line, sizeof(line), status_file)) {
        if (strncmp(line, "VmRSS:", 6) == 0) {
            long memory_kb;
            sscanf(line, "VmRSS: %ld kB", &memory_kb);

            LOG_DEBUG("Current memory usage: %ld KB", memory_kb);

            if (memory_kb > 100 * 1024) { // 100MB阈值
                LOG_WARN("High memory usage detected: %ld KB", memory_kb);
            } else if (memory_kb < 10 * 1024) { // 10MB
                LOG_TRACE("Memory usage normal: %ld KB", memory_kb);
            }
            break;
        }
    }

    fclose(status_file);
}

// 网关系统主函数示例
int main() {
    printf("=== 高性能日志组件演示程序 ===\n");

    // 设置信号处理
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // 初始化平台接口
    if (platform_linux_init() != 0) {
        fprintf(stderr, "Failed to initialize Linux platform\n");
        return -1;
    }

    // 注册平台接口
    if (log_register_platform(get_linux_platform_interface()) != 0) {
        fprintf(stderr, "Failed to register platform interface\n");
        return -1;
    }

    // 配置日志系统
    log_config_t config = {
        .min_level = LOG_LEVEL_DEBUG,  // 设置为DEBUG级别以查看更多日志
        .output_mask = LOG_OUTPUT_CONSOLE | LOG_OUTPUT_FILE,
        .buffer_size = 8192,  // 增大缓冲区以获得更好的性能
        .log_filename = "gateway_demo.log",
        .max_file_size = 5 * 1024 * 1024, // 5MB
        .max_backup_count = 3,
        .syslog_server = "127.0.0.1",
        .syslog_port = 514,
        .writer_thread_priority = 0,
        .batch_size = 50
    };

    // 初始化日志系统
    if (log_system_init(&config) != 0) {
        fprintf(stderr, "Failed to initialize log system\n");
        return -1;
    }

    LOG_INFO("=== 网关系统启动 ===");
    LOG_INFO("Log system initialized successfully");
    LOG_INFO("Log level: DEBUG, Output: Console + File");

    // 创建模拟设备
    device_manager_t manager = {0};
    manager.device_count = 8;
    manager.devices = malloc(manager.device_count * sizeof(device_t));
    manager.running = true;

    // 初始化设备
    LOG_INFO("Initializing %d devices...", manager.device_count);
    for (int i = 0; i < manager.device_count; i++) {
        snprintf(manager.devices[i].name, sizeof(manager.devices[i].name),
                "Modbus_Device_%02d", i + 1);
        manager.devices[i].id = 1001 + i;
        manager.devices[i].online = false;

        if (modbus_device_init(&manager.devices[i]) != 0) {
            LOG_ERROR("Failed to initialize device %s", manager.devices[i].name);
        }
    }

    // 创建设备监控线程
    pthread_t monitor_thread;
    if (pthread_create(&monitor_thread, NULL, device_monitor_thread, &manager) != 0) {
        LOG_ERROR("Failed to create device monitor thread");
        manager.running = false;
    } else {
        LOG_INFO("Device monitor thread created successfully");
    }

    // 主循环
    LOG_INFO("Entering main loop...");
    int main_loop_count = 0;

    while (g_running) {
        main_loop_count++;

        // 定期记录系统状态
        if (main_loop_count % 20 == 0) {
            LOG_INFO("System status check - Loop: %d", main_loop_count);
            log_memory_monitor();
        }

        // 模拟一些网关操作
        if (main_loop_count % 50 == 0) {
            LOG_DEBUG("Performing periodic maintenance tasks");
        }

        // 模拟警告和错误
        if (main_loop_count % 100 == 0) {
            LOG_WARN("Periodic warning: System temperature high (simulated)");
        }

        sleep(1);
    }

    // 清理
    LOG_INFO("=== 网关系统正常关闭 ===");
    manager.running = false;
    pthread_join(monitor_thread, NULL);

    // 性能测试
    LOG_INFO("Running final performance test...");
    log_performance_test();

    // 清理设备
    free(manager.devices);

    // 清理日志系统
    log_system_cleanup();

    printf("日志组件演示程序结束\n");
    return 0;
}