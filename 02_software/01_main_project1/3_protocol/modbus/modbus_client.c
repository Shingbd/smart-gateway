#include <modbus_client.h>
#include <log/log.h>
#include <errno.h>
#include <stdio.h>



modbus_t *g_modbus_ctx = NULL;


/**
 * @brief 初始化Modbus RTU连接
 * @param config Modbus配置
 * @return 0成功，-1失败
 */
int modbus_rtu_init(const modbus_config_t *config) {
    // 创建RTU上下文
    g_modbus_ctx = modbus_new_rtu(config->device,
                                  config->baud_rate,
                                  config->parity,
                                  config->data_bits,
                                  config->stop_bits);
    if (g_modbus_ctx == NULL) {
        LOG_ERROR("创建modbus设备失败:%s",modbus_strerror(errno));
        return -1;
    }

    // 设置调试模式
    modbus_set_debug(g_modbus_ctx, TRUE);

    // 设置从设备地址
    if (modbus_set_slave(g_modbus_ctx, config->slave_id) == -1) {
        LOG_ERROR("Failed to set slave ID: %s\n",
                modbus_strerror(errno));
        modbus_free(g_modbus_ctx);
        g_modbus_ctx = NULL;
        return -1;
    }

    // 设置超时
    if (modbus_set_response_timeout(g_modbus_ctx,
                                   config->response_timeout_sec, 0) == -1) {
        LOG_ERROR("Failed to set response timeout: %s\n",
                modbus_strerror(errno));
        modbus_free(g_modbus_ctx);
        g_modbus_ctx = NULL;
        return -1;
    }

    if (modbus_set_byte_timeout(g_modbus_ctx,
                               0, config->byte_timeout_usec) == -1) {
        LOG_ERROR("Failed to set byte timeout: %s\n",
                modbus_strerror(errno));
        modbus_free(g_modbus_ctx);
        g_modbus_ctx = NULL;
        return -1;
    }

    // 连接设备
    if (modbus_connect(g_modbus_ctx) == -1) {
        LOG_ERROR("Modbus connection failed: %s\n",
                modbus_strerror(errno));
        modbus_free(g_modbus_ctx);
        g_modbus_ctx = NULL;
        return -1;
    }

    LOG_INFO("Modbus RTU initialized successfully:\n");
    LOG_INFO("  Device: %s\n", config->device);
    LOG_INFO("  Baud rate: %d\n", config->baud_rate);
    LOG_INFO("  Slave ID: %d\n", config->slave_id);
    LOG_INFO("  Response timeout: %d seconds\n", config->response_timeout_sec);

    return 0;
}

/**
 * @brief 读取保持寄存器
 * @param start_addr 起始地址
 * @param count 寄存器数量
 * @param values 读取值存储数组
 * @return 实际读取的寄存器数量，-1表示失败
 */
int modbus_read_holding_registers(int start_addr, int count, uint16_t *values) {
    if (g_modbus_ctx == NULL || values == NULL) {
        return -1;
    }

    int rc = modbus_read_registers(g_modbus_ctx, start_addr, count, values);
    if (rc == -1) {
        LOG_ERROR("Read holding registers failed: %s\n",
                modbus_strerror(errno));
        return -1;
    }

    LOG_TRACE("Read %d holding registers from address %d:\n", rc, start_addr);
    for (int i = 0; i < rc; i++) {
        LOG_INFO("  [%d] = %d (0x%04X)\n", start_addr + i, values[i], values[i]);
    }

    return rc;
}

/**
 * @brief 写入单个保持寄存器
 * @param address 寄存器地址
 * @param value 写入值
 * @return 0成功，-1失败
 */
int modbus_write_holding_register(int address, uint16_t value) {
    if (g_modbus_ctx == NULL) {
        return -1;
    }

    int rc = modbus_write_register(g_modbus_ctx, address, value);
    if (rc == -1) {
        LOG_ERROR("Write holding register failed: %s\n",
                modbus_strerror(errno));
        return -1;
    }

    LOG_TRACE("Write holding register [%d] = %d (0x%04X) successfully\n",
           address, value, value);

    return 0;
}

/**
 * @brief 写入多个保持寄存器
 * @param start_addr 起始地址
 * @param count 寄存器数量
 * @param values 写入值数组
 * @return 实际写入的寄存器数量，-1失败
 */
int modbus_write_holding_registers(int start_addr, int count, const uint16_t *values) {
    if (g_modbus_ctx == NULL || values == NULL) {
        return -1;
    }

    int rc = modbus_write_registers(g_modbus_ctx, start_addr, count, values);
    if (rc == -1) {
        LOG_ERROR("Write holding registers failed: %s\n",
                modbus_strerror(errno));
        return -1;
    }

    LOG_TRACE("Write %d holding registers from address %d:\n", rc, start_addr);
    for (int i = 0; i < rc; i++) {
        LOG_INFO("  [%d] = %d (0x%04X)\n", start_addr + i, values[i], values[i]);
    }

    return rc;
}


/**
 * @brief 读取输入寄存器（只读）
 * @param start_addr 起始地址
 * @param count 寄存器数量
 * @param values 读取值存储数组
 * @return 实际读取的寄存器数量，-1失败
 */
int modbus_read_inputregisters(int start_addr, int count, uint16_t *values) {
    if (g_modbus_ctx == NULL || values == NULL) {
        return -1;
    }

    int rc = modbus_read_input_registers(g_modbus_ctx, start_addr, count, values);
    if (rc == -1) {
        LOG_ERROR("Read input registers failed: %s\n",
                modbus_strerror(errno));
        return -1;
    }

    LOG_TRACE("Read %d input registers from address %d:\n", rc, start_addr);
    for (int i = 0; i < rc; i++) {
        LOG_INFO("  [%d] = %d (0x%04X)\n", start_addr + i, values[i], values[i]);
    }

    return rc;
}

/**
 * @brief 读取线圈状态
 * @param start_addr 起始地址
 * @param count 线圈数量
 * @param values 读取值存储数组
 * @return 实际读取的线圈数量，-1失败
 */
int modbus_read_coils(int start_addr, int count, uint8_t *values) {
    if (g_modbus_ctx == NULL || values == NULL) {
        return -1;
    }

    int rc = modbus_read_bits(g_modbus_ctx, start_addr, count, values);
    if (rc == -1) {
        LOG_ERROR("Read coils failed: %s\n",
                modbus_strerror(errno));
        return -1;
    }

    LOG_TRACE("Read %d coils from address %d:\n", rc, start_addr);
    for (int i = 0; i < rc; i++) {
        LOG_INFO("  [%d] = %s\n", start_addr + i, values[i] ? "ON" : "OFF");
    }

    return rc;
}

/**
 * @brief 写入单个线圈
 * @param address 线圈地址
 * @param value 写入值（TRUE/FALSE）
 * @return 0成功，-1失败
 */
int modbus_write_coil(int address, int value) {
    if (g_modbus_ctx == NULL) {
        return -1;
    }

    int rc = modbus_write_bit(g_modbus_ctx, address, value);
    if (rc == -1) {
        LOG_ERROR("Write coil failed: %s\n",
                modbus_strerror(errno));
        return -1;
    }

    LOG_TRACE("Write coil [%d] = %s successfully\n",
           address, value ? "ON" : "OFF");

    return 0;
}

/**
 * @brief 清理Modbus连接
 */
void modbus_cleanup(void) {
    if (g_modbus_ctx != NULL) {
        modbus_close(g_modbus_ctx);
        modbus_free(g_modbus_ctx);
        g_modbus_ctx = NULL;
        LOG_INFO("Modbus connection closed\n");
    }
}

/**
 * @brief 示例：设备状态监控
 */
void example_device_monitoring(void) {
    LOG_INFO("\n=== Device Monitoring Example ===\n");

    // 假设设备的状态寄存器分布
    // 地址0-3: 输入寄存器（设备状态）
    // 地址100-103: 保持寄存器（可配置参数）

    uint16_t status_regs[4];
    uint16_t config_regs[4];

    // 读取设备状态
    if (modbus_read_inputregisters(0, 4, status_regs) > 0) {
        LOG_INFO("Device Status:\n");
        LOG_INFO("  Voltage: %d V\n", status_regs[0]);
        LOG_INFO("  Current: %d mA\n", status_regs[1]);
        LOG_INFO("  Temperature: %d °C\n", status_regs[2]);
        LOG_INFO("  Error Code: %d\n", status_regs[3]);
    }

    // 读取设备配置
    if (modbus_read_holding_registers(100, 4, config_regs) > 0) {
        LOG_INFO("Device Configuration:\n");
        LOG_INFO("  Max Voltage: %d V\n", config_regs[0]);
        LOG_INFO("  Max Current: %d mA\n", config_regs[1]);
        LOG_INFO("  Alarm Temp: %d °C\n", config_regs[2]);
        LOG_INFO("  Device ID: %d\n", config_regs[3]);
    }
}