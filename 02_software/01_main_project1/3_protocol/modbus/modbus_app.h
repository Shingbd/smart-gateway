#ifndef _MODBUS_H_
#define _MODBUS_H_

#include <modbus-rtu.h>
#include <modbus.h>

// Modbus设备配置
typedef struct {
    char device[64];      // 串口设备路径
    int baud_rate;        // 波特率
    char parity;          // 奇偶校验 'N', 'O', 'E'
    int data_bits;        // 数据位数
    int stop_bits;        // 停止位数
    int slave_id;         // 从设备地址
    int response_timeout_sec;   // 响应超时（秒）
    int byte_timeout_usec;      // 字节超时（微秒）
} modbus_config_t;

int modbus_rtu_init(const modbus_config_t *config) ;
int modbus_read_holding_registers(int start_addr, int count, uint16_t *values) ;
int modbus_write_holding_register(int address, uint16_t value) ;
int modbus_write_holding_registers(int start_addr, int count, const uint16_t *values) ;
int modbus_read_inputregisters(int start_addr, int count, uint16_t *values) ;
int modbus_read_coils(int start_addr, int count, uint8_t *values) ;
int modbus_write_coil(int address, int value) ;
void modbus_cleanup(void) ;

#endif 