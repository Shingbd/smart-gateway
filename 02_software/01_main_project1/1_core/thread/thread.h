//
// Created by sky on 2025/12/9.
//

#ifndef HOME_GATWAY_THREAD_H
#define HOME_GATWAY_THREAD_H

#include <pthread.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>

// 线程状态枚举
typedef enum {
    THREAD_STATE_UNINITIALIZED = 0,
    THREAD_STATE_INITIALIZED,
    THREAD_STATE_RUNNING,
    THREAD_STATE_STOPPING,
    THREAD_STATE_STOPPED,
    THREAD_STATE_ERROR
} thread_state_t;

// 线程类型枚举
typedef enum {
    THREAD_TYPE_MQTT_SERVER = 0,
    THREAD_TYPE_MODBUS_SERVER,
    THREAD_TYPE_CONVERT_SERVER,
    THREAD_TYPE_PUBLISH_SERVER,
    THREAD_TYPE_COUNT
} thread_type_t;

// 线程信息结构
typedef struct {
    pthread_t thread_id;           // 线程ID
    thread_type_t type;            // 线程类型
    thread_state_t state;          // 线程状态
    const char* name;              // 线程名称
    void* (*thread_func)(void*);   // 线程函数
    void* arg;                     // 线程参数
    bool should_stop;              // 停止标志
    int error_code;                // 错误代码
    pthread_mutex_t state_mutex;   // 状态互斥锁
} thread_info_t;

// 线程管理器结构
typedef struct {
    thread_info_t threads[THREAD_TYPE_COUNT];  // 线程数组
    bool initialized;                          // 初始化标志
    pthread_mutex_t manager_mutex;             // 管理器互斥锁
} thread_manager_t;

// 公共接口函数
int thread_manager_init(thread_manager_t* manager);
int thread_create(thread_manager_t* manager, thread_type_t type,
                  void* (*thread_func)(void*), void* arg);
int thread_start(thread_manager_t* manager, thread_type_t type);
int thread_stop(thread_manager_t* manager, thread_type_t type);
int thread_stop_all(thread_manager_t* manager);
int thread_join(thread_manager_t* manager, thread_type_t type);
int thread_join_all(thread_manager_t* manager);
thread_state_t thread_get_state(thread_manager_t* manager, thread_type_t type);
const char* thread_get_name(thread_type_t type);
const char* thread_state_to_string(thread_state_t state);
void thread_manager_cleanup(thread_manager_t* manager);

// 线程控制宏
#define THREAD_STOP_CHECK(manager, type) \
    do { \
        if (thread_should_stop(manager, type)) { \
            LOG_INFO("Thread %s received stop signal", thread_get_name(type)); \
            return NULL; \
        } \
    } while(0)

// 内部辅助函数
bool thread_should_stop(thread_manager_t* manager, thread_type_t type);

#endif //HOME_GATWAY_THREAD_H