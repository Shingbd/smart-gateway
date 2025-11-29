//
// Created by sky on 2025/11/28.
//

#include "../../01_inc/utils/log_usage_example.h"
#include "../../01_inc/utils/platform_linux.h"
#include "../../01_inc/utils/platform_stm32.h"

// Linux平台使用示例
int linux_log_example(void) {
    // 1. 初始化平台
    if (platform_linux_init() != 0) {
        return -1;
    }

    // 2. 注册平台接口
    if (log_register_platform(get_linux_platform_interface()) != 0) {
        return -2;
    }

    // 3. 配置日志系统
    log_config_t config = {
        .min_level = LOG_LEVEL_DEBUG,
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

    // 4. 初始化日志系统
    if (log_system_init(&config) != 0) {
        return -3;
    }

    // 5. 使用日志
    LOG_INFO("Linux日志系统初始化成功");
    LOG_DEBUG("这是一条调试信息");
    LOG_WARN("这是一条警告信息");
    LOG_ERROR("这是一条错误信息");

    // 模拟一些工作
    for (int i = 0; i < 5; i++) {
        LOG_INFO("处理任务 %d", i);
        usleep(100000); // 100ms
    }

    // 6. 清理资源
    log_system_cleanup();

    return 0;
}

// STM32平台使用示例
int stm32_log_example(void) {
    // 1. 初始化STM32平台
    if (platform_stm32_init() != 0) {
        return -1;
    }

    // 2. 注册平台接口
    if (log_register_platform(get_stm32_platform_interface()) != 0) {
        return -2;
    }

    // 3. 配置日志系统
    log_config_t config = {
        .min_level = LOG_LEVEL_INFO,
        .output_mask = LOG_OUTPUT_CONSOLE, // STM32通常只输出到控制台
        .buffer_size = 1024, // 减小缓冲区以节省内存
        .log_filename = "gateway.log",
        .max_file_size = 1024 * 1024, // 1MB
        .max_backup_count = 2,
        .syslog_server = "",
        .syslog_port = 0,
        .writer_thread_priority = 2,
        .batch_size = 10
    };

    // 4. 初始化日志系统
    if (log_system_init(&config) != 0) {
        return -3;
    }

    // 5. 使用日志
    LOG_INFO("STM32日志系统初始化成功");
    LOG_DEBUG("这是一条调试信息");
    LOG_WARN("这是一条警告信息");
    LOG_ERROR("这是一条错误信息");

    // 模拟一些工作
    for (int i = 0; i < 5; i++) {
        LOG_INFO("处理任务 %d", i);
        vTaskDelay(pdMS_TO_TICKS(100)); // 100ms
    }

    // 6. 清理资源
    log_system_cleanup();

    return 0;
}

// 平台通用接口 - 根据编译时定义选择平台
int log_example_platform_init(void) {
#ifdef STM32_PLATFORM
    return stm32_log_example();
#else
    return linux_log_example();
#endif
}