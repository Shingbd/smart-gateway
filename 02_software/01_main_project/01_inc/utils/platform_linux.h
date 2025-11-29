//
// Created by sky on 2025/11/28.
//

#ifndef HOME_GATWAY_PLATFORM_LINUX_H
#define HOME_GATWAY_PLATFORM_LINUX_H

#include "../../01_inc/utils/log.h"

// Linux平台特定头文件
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <unistd.h>
#include <sys/time.h>

// Linux平台实现函数声明
int platform_linux_init(void);
const platform_interface_t* get_linux_platform_interface(void);

#endif //HOME_GATWAY_PLATFORM_LINUX_H