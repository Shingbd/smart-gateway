# 日志系统重构说明

## 概述

本日志系统已重构为使用依赖注入模式，将所有平台相关操作抽象为接口，实现了跨平台移植的零代码更改。

## 架构设计

### 核心组件

1. **平台抽象层** (`platform_interface_t`)
   - 线程管理接口
   - 互斥锁接口
   - 信号量接口
   - 时间接口
   - 内存管理接口
   - 文件操作接口
   - 原子操作接口

2. **日志核心层** (`log.h`, `log.c`)
   - 日志条目管理
   - 环形缓冲区
   - 异步写入
   - 文件轮转

3. **平台实现层**
   - Linux实现 (`platform_linux.c`)
   - STM32实现 (`platform_stm32.c`)

## 使用方法

### Linux平台

```c
#include "utils/platform_linux.h"
#include "utils/log.h"

int main() {
    // 1. 初始化平台
    platform_linux_init();

    // 2. 注册平台接口
    log_register_platform(get_linux_platform_interface());

    // 3. 配置日志系统
    log_config_t config = {
        .min_level = LOG_LEVEL_INFO,
        .output_mask = LOG_OUTPUT_CONSOLE | LOG_OUTPUT_FILE,
        // ... 其他配置
    };

    // 4. 初始化日志系统
    log_system_init(&config);

    // 5. 使用日志
    LOG_INFO("Hello, Linux!");

    // 6. 清理资源
    log_system_cleanup();

    return 0;
}
```

### STM32平台

```c
#include "utils/platform_stm32.h"
#include "utils/log.h"

int main() {
    // 1. 初始化STM32平台
    HAL_Init();
    platform_stm32_init();

    // 2. 注册平台接口
    log_register_platform(get_stm32_platform_interface());

    // 3. 配置日志系统
    log_config_t config = {
        .min_level = LOG_LEVEL_DEBUG,
        .output_mask = LOG_OUTPUT_CONSOLE, // 通常只输出到UART
        // ... 其他配置
    };

    // 4. 初始化日志系统
    log_system_init(&config);

    // 5. 使用日志
    LOG_INFO("Hello, STM32!");

    // 6. 清理资源
    log_system_cleanup();

    return 0;
}
```

## 移植到新平台

要移植到新的平台，只需要实现 `platform_interface_t` 接口：

1. 创建平台头文件 `platform_new.h`
2. 创建平台实现文件 `platform_new.c`
3. 实现所有接口函数
4. 注册平台接口即可

### 示例：新平台实现

```c
// platform_new.c
static int new_thread_create(thread_handle_t *thread, thread_func_t func, void *arg) {
    // 实现线程创建
}

static int new_mutex_init(mutex_handle_t *mutex) {
    // 实现互斥锁初始化
}

// ... 实现其他接口

static const platform_interface_t new_platform = {
    .thread = {
        .create = new_thread_create,
        // ... 其他线程接口
    },
    // ... 其他接口
};

const platform_interface_t* get_new_platform_interface(void) {
    return &new_platform;
}
```

## 关键特性

### 1. 完全平台无关
- 日志核心代码不包含任何平台相关代码
- 通过接口调用平台功能
- 零代码更改即可移植

### 2. 高性能设计
- 无锁环形缓冲区
- 批量文件写入
- 原子操作优化

### 3. 丰富的功能
- 多级别日志
- 文件轮转
- 异步写入
- 多输出目标

### 4. 内存安全
- 边界检查
- 资源自动清理
- 错误处理完善

## 编译配置

### Linux编译
```bash
gcc -o log_test log_usage_example.c log.c platform_linux.c -lpthread
```

### STM32编译
```c
// 在STM32项目中包含相关文件，确保FreeRTOS配置正确
// 在CMakeLists.txt中添加：
# target_sources(app PRIVATE
#     log.c
#     platform_stm32.c
#     log_usage_example.c
# )
```

## 注意事项

1. **STM32文件操作**：当前STM32实现中文件操作为占位符，需要根据实际存储介质（SD卡、Flash等）实现具体功能

2. **内存管理**：STM32使用FreeRTOS的内存分配，注意栈大小配置

3. **线程安全**：FreeRTOS的实现中，某些操作可能需要临界区保护

4. **时间精度**：不同平台的时间精度可能不同，需根据应用需求调整

## 性能对比

| 平台 | 线程创建开销 | 互斥锁开销 | 信号量开销 | 内存分配 |
|------|-------------|-----------|-----------|----------|
| Linux | 中等 | 低 | 低 | 动态 |
| STM32 | 低 | 低 | 中等 | 静态/动态 |

通过依赖注入设计，日志系统在不同平台上都能获得最佳性能表现。