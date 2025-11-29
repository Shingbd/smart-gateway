//
// Created by sky on 2025/11/28.
//

#ifndef HOME_GATWAY_PLATFORM_STM32_H
#define HOME_GATWAY_PLATFORM_STM32_H

#include "../../01_inc/utils/log.h"

// STM32平台特定头文件
#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "timers.h"

// STM32平台实现函数声明
int platform_stm32_init(void);
const platform_interface_t* get_stm32_platform_interface(void);

#endif //HOME_GATWAY_PLATFORM_STM32_H