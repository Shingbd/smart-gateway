//
// Created by sky on 2025/11/28.
//

#define _GNU_SOURCE
#include "platform_linux.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>
#include <stdatomic.h>
#include <semaphore.h>
#include <sys/time.h>

// 线程实现
static int linux_thread_create(thread_handle_t *thread, thread_func_t func, void *arg) {
    return pthread_create((pthread_t*)thread, NULL, func, arg);
}

static int linux_thread_join(thread_handle_t thread) {
    return pthread_join((pthread_t)thread, NULL);
}

static void linux_thread_set_name(thread_handle_t thread, const char *name) {
    pthread_setname_np((pthread_t)thread, name);
}

static uint32_t linux_thread_get_id(void) {
    return (uint32_t)pthread_self();
}

static void linux_thread_exit(void *retval) {
    pthread_exit(retval);
}

// 互斥锁实现
static int linux_mutex_init(mutex_handle_t *mutex) {
    return pthread_mutex_init((pthread_mutex_t*)mutex, NULL);
}

static int linux_mutex_lock(mutex_handle_t mutex) {
    return pthread_mutex_lock((pthread_mutex_t*)mutex);
}

static int linux_mutex_unlock(mutex_handle_t mutex) {
    return pthread_mutex_unlock((pthread_mutex_t*)mutex);
}

static int linux_mutex_destroy(mutex_handle_t mutex) {
    return pthread_mutex_destroy((pthread_mutex_t*)mutex);
}

// 信号量实现
static int linux_sem_init(sem_handle_t *sem, unsigned int value) {
    sem_t* sem_ptr = (sem_t*)sem;
    return sem_init(sem_ptr, 0, value);
}

static int linux_sem_wait(sem_handle_t sem) {
    sem_t* sem_ptr = (sem_t*)sem;
    return sem_wait(sem_ptr);
}

static int linux_sem_post(sem_handle_t sem) {
    sem_t* sem_ptr = (sem_t*)sem;
    return sem_post(sem_ptr);
}

static int linux_sem_destroy(sem_handle_t sem) {
    sem_t* sem_ptr = (sem_t*)sem;
    return sem_destroy(sem_ptr);
}

// 时间实现
static int linux_time_get(platform_time_t *time) {
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0) {
        return -1;
    }
    time->seconds = tv.tv_sec;
    time->microseconds = tv.tv_usec;
    return 0;
}

static void linux_time_to_tm(uint64_t seconds, struct tm *tm) {
    time_t time_val = (time_t)seconds;
    localtime_r(&time_val, tm);
}

// 内存管理实现
static void* linux_malloc(size_t size) {
    return malloc(size);
}

static void* linux_aligned_alloc(size_t alignment, size_t size) {
    return aligned_alloc(alignment, size);
}

static void linux_free(void *ptr) {
    free(ptr);
}

// 文件操作实现
static file_handle_t linux_file_open(const char *filename, const char *mode) {
    return fopen(filename, mode);
}

static int linux_file_close(file_handle_t file) {
    return fclose((FILE*)file);
}

static size_t linux_file_write(const void *ptr, size_t size, size_t count, file_handle_t file) {
    return fwrite(ptr, size, count, (FILE*)file);
}

static int linux_file_flush(file_handle_t file) {
    return fflush((FILE*)file);
}

static long linux_file_tell(file_handle_t file) {
    return ftell((FILE*)file);
}

static int linux_file_rename(const char *oldname, const char *newname) {
    return rename(oldname, newname);
}

static int linux_file_setvbuf(file_handle_t file, char *buffer, int mode, size_t size) {
    return setvbuf((FILE*)file, buffer, mode, size);
}

// 原子操作实现 - 使用C11原子操作确保ARM64兼容性
static uint32_t linux_atomic_load(volatile uint32_t *ptr) {
    return atomic_load_explicit((_Atomic uint32_t*)ptr, memory_order_acquire);
}

static void linux_atomic_store(volatile uint32_t *ptr, uint32_t val) {
    atomic_store_explicit((_Atomic uint32_t*)ptr, val, memory_order_release);
}

static uint32_t linux_atomic_fetch_add(volatile uint32_t *ptr, uint32_t val) {
    return atomic_fetch_add_explicit((_Atomic uint32_t*)ptr, val, memory_order_acq_rel);
}

static bool linux_atomic_compare_exchange_weak(volatile uint32_t *ptr, uint32_t *expected, uint32_t desired) {
    return atomic_compare_exchange_weak_explicit((_Atomic uint32_t*)ptr, expected, desired,
                                           memory_order_acq_rel, memory_order_acquire);
}

// Linux平台接口实例
static const platform_interface_t linux_platform = {
    .thread = {
        .create = linux_thread_create,
        .join = linux_thread_join,
        .set_name = linux_thread_set_name,
        .get_id = linux_thread_get_id,
        .exit = linux_thread_exit
    },
    .mutex = {
        .init = linux_mutex_init,
        .lock = linux_mutex_lock,
        .unlock = linux_mutex_unlock,
        .destroy = linux_mutex_destroy
    },
    .semaphore = {
        .init = linux_sem_init,
        .wait = linux_sem_wait,
        .post = linux_sem_post,
        .destroy = linux_sem_destroy
    },
    .time = {
        .get_time = linux_time_get,
        .time_to_tm = linux_time_to_tm
    },
    .memory = {
        .malloc = linux_malloc,
        .aligned_alloc = linux_aligned_alloc,
        .free = linux_free
    },
    .file = {
        .open = linux_file_open,
        .close = linux_file_close,
        .write = linux_file_write,
        .flush = linux_file_flush,
        .tell = linux_file_tell,
        .rename = linux_file_rename,
        .setvbuf = linux_file_setvbuf
    },
    .atomic = {
        .load = linux_atomic_load,
        .store = linux_atomic_store,
        .fetch_add = linux_atomic_fetch_add,
        .compare_exchange_weak = linux_atomic_compare_exchange_weak
    }
};

// 平台初始化
int platform_linux_init(void) {
    // Linux平台通常不需要特殊初始化
    return 0;
}

// 获取Linux平台接口
const platform_interface_t* get_linux_platform_interface(void) {
    return &linux_platform;
}