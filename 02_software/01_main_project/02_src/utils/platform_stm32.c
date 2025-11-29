//
// Created by sky on 2025/11/28.
//

#include "../../01_inc/utils/platform_stm32.h"
#include <string.h>
#include <stdio.h>

// 线程实现
static int stm32_thread_create(thread_handle_t *thread, thread_func_t func, void *arg) {
    return xTaskCreate(func, "LogWriter", 1024, arg, 2, (TaskHandle_t*)thread) == pdTRUE ? 0 : -1;
}

static int stm32_thread_join(thread_handle_t thread) {
    // FreeRTOS不支持join，使用通知机制
    vTaskDelete((TaskHandle_t)thread);
    return 0;
}

static void stm32_thread_set_name(thread_handle_t thread, const char *name) {
    vTaskSetName((TaskHandle_t)thread, name);
}

static uint32_t stm32_thread_get_id(void) {
    return (uint32_t)xTaskGetCurrentTaskHandle();
}

static void stm32_thread_exit(void *retval) {
    vTaskDelete(NULL);
}

// 互斥锁实现
static int stm32_mutex_init(mutex_handle_t *mutex) {
    *mutex = xSemaphoreCreateMutex();
    return (*mutex != NULL) ? 0 : -1;
}

static int stm32_mutex_lock(mutex_handle_t mutex) {
    return (xSemaphoreTake((SemaphoreHandle_t)mutex, portMAX_DELAY) == pdTRUE) ? 0 : -1;
}

static int stm32_mutex_unlock(mutex_handle_t mutex) {
    return (xSemaphoreGive((SemaphoreHandle_t)mutex) == pdTRUE) ? 0 : -1;
}

static int stm32_mutex_destroy(mutex_handle_t mutex) {
    vSemaphoreDelete((SemaphoreHandle_t)mutex);
    return 0;
}

// 信号量实现
static int stm32_sem_init(sem_handle_t *sem, unsigned int value) {
    *sem = xSemaphoreCreateCounting(10, value);
    return (*sem != NULL) ? 0 : -1;
}

static int stm32_sem_wait(sem_handle_t sem) {
    return (xSemaphoreTake((SemaphoreHandle_t)sem, portMAX_DELAY) == pdTRUE) ? 0 : -1;
}

static int stm32_sem_post(sem_handle_t sem) {
    return (xSemaphoreGive((SemaphoreHandle_t)sem) == pdTRUE) ? 0 : -1;
}

static int stm32_sem_destroy(sem_handle_t sem) {
    vSemaphoreDelete((SemaphoreHandle_t)sem);
    return 0;
}

// 时间实现
static int stm32_time_get(platform_time_t *time) {
    uint64_t tick_count = xTaskGetTickCount();
    time->seconds = tick_count / configTICK_RATE_HZ;
    time->microseconds = ((tick_count % configTICK_RATE_HZ) * 1000000) / configTICK_RATE_HZ;
    return 0;
}

static void stm32_time_to_tm(uint64_t seconds, struct tm *tm) {
    // 简化的时间转换实现，实际应用中可能需要RTC驱动
    time_t time_val = (time_t)seconds;
    localtime_r(&time_val, tm);
}

// 内存管理实现
static void* stm32_malloc(size_t size) {
    return pvPortMalloc(size);
}

static void* stm32_aligned_alloc(size_t alignment, size_t size) {
    // FreeRTOS的pvPortMalloc通常是8字节对齐的
    // 如果需要更高的对齐，需要实现自定义的对齐分配
    return pvPortMalloc(size);
}

static void stm32_free(void *ptr) {
    vPortFree(ptr);
}

// 文件操作实现（简化版，STM32可能需要使用SD卡或Flash存储）
static file_handle_t stm32_file_open(const char *filename, const char *mode) {
    // 这里需要根据具体存储介质实现
    // 例如使用FatFS或自定义的Flash文件系统
    return NULL; // 占位实现
}

static int stm32_file_close(file_handle_t file) {
    return 0; // 占位实现
}

static size_t stm32_file_write(const void *ptr, size_t size, size_t count, file_handle_t file) {
    return 0; // 占位实现
}

static int stm32_file_flush(file_handle_t file) {
    return 0; // 占位实现
}

static long stm32_file_tell(file_handle_t file) {
    return 0; // 占位实现
}

static int stm32_file_rename(const char *oldname, const char *newname) {
    return 0; // 占位实现
}

static int stm32_file_setvbuf(file_handle_t file, char *buffer, int mode, size_t size) {
    return 0; // 占位实现
}

// 原子操作实现
static uint32_t stm32_atomic_load(volatile uint32_t *ptr) {
    taskENTER_CRITICAL();
    uint32_t value = *ptr;
    taskEXIT_CRITICAL();
    return value;
}

static void stm32_atomic_store(volatile uint32_t *ptr, uint32_t val) {
    taskENTER_CRITICAL();
    *ptr = val;
    taskEXIT_CRITICAL();
}

static uint32_t stm32_atomic_fetch_add(volatile uint32_t *ptr, uint32_t val) {
    taskENTER_CRITICAL();
    uint32_t old_value = *ptr;
    *ptr = old_value + val;
    taskEXIT_CRITICAL();
    return old_value;
}

static bool stm32_atomic_compare_exchange_weak(volatile uint32_t *ptr, uint32_t *expected, uint32_t desired) {
    taskENTER_CRITICAL();
    if (*ptr == *expected) {
        *ptr = desired;
        taskEXIT_CRITICAL();
        return true;
    } else {
        *expected = *ptr;
        taskEXIT_CRITICAL();
        return false;
    }
}

// STM32平台接口实例
static const platform_interface_t stm32_platform = {
    .thread = {
        .create = stm32_thread_create,
        .join = stm32_thread_join,
        .set_name = stm32_thread_set_name,
        .get_id = stm32_thread_get_id,
        .exit = stm32_thread_exit
    },
    .mutex = {
        .init = stm32_mutex_init,
        .lock = stm32_mutex_lock,
        .unlock = stm32_mutex_unlock,
        .destroy = stm32_mutex_destroy
    },
    .semaphore = {
        .init = stm32_sem_init,
        .wait = stm32_sem_wait,
        .post = stm32_sem_post,
        .destroy = stm32_sem_destroy
    },
    .time = {
        .get_time = stm32_time_get,
        .time_to_tm = stm32_time_to_tm
    },
    .memory = {
        .malloc = stm32_malloc,
        .aligned_alloc = stm32_aligned_alloc,
        .free = stm32_free
    },
    .file = {
        .open = stm32_file_open,
        .close = stm32_file_close,
        .write = stm32_file_write,
        .flush = stm32_file_flush,
        .tell = stm32_file_tell,
        .rename = stm32_file_rename,
        .setvbuf = stm32_file_setvbuf
    },
    .atomic = {
        .load = stm32_atomic_load,
        .store = stm32_atomic_store,
        .fetch_add = stm32_atomic_fetch_add,
        .compare_exchange_weak = stm32_atomic_compare_exchange_weak
    }
};

// 平台初始化
int platform_stm32_init(void) {
    // 初始化HAL库
    HAL_Init();

    // 配置系统时钟
    SystemClock_Config(); // 需要用户提供这个函数

    // 初始化FreeRTOS
    // 通常由CMSIS-RTOS初始化处理

    return 0;
}

// 获取STM32平台接口
const platform_interface_t* get_stm32_platform_interface(void) {
    return &stm32_platform;
}