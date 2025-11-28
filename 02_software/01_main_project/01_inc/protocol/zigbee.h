#ifndef _ZIGBEE_H_
#define _ZIGBEE_H_

#include "stdio.h"
#include "stdint.h"

typedef struct {
    uint8_t addr; // 设备地址
    uint16_t INID; // 设备网络ID
    uint8_t channel; // 设备信道
    int baudrate; // 设备波特率
}zigbee_config_t;

typedef struct{

};

typedef struct {
    void *instance;
    zigbee_config_t zigbee_config;
}zigbee_t;

uint8_t zigbee_add(zigbee_config_t zigbee_config, void* instance);


#endif /* _ZIGBEE_H_ */