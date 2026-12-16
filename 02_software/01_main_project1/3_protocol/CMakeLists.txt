# 协议模块
cmake_minimum_required(VERSION 3.10.0)

# 收集协议模块源文件
set(PROTOCOL_SOURCES
    mqtt/mqtt_client.c
    mqtt/mqtt_discovery.c
    zigbee/zigbee.c
)

# 创建协议静态库
add_library(protocol STATIC ${PROTOCOL_SOURCES})

# 设置包含目录
target_include_directories(protocol PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/mqtt
    ${CMAKE_CURRENT_SOURCE_DIR}/zigbee
    ${CMAKE_CURRENT_SOURCE_DIR}/../1_core/device
    ${CMAKE_CURRENT_SOURCE_DIR}/../2_untils
    ${CMAKE_CURRENT_SOURCE_DIR}/../2_untils/list
    ${CMAKE_CURRENT_SOURCE_DIR}/../2_untils/log
    ${CMAKE_CURRENT_SOURCE_DIR}/../4_driver
    ${CMAKE_CURRENT_SOURCE_DIR}/../5_lib/paho.mqtt.c_result/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../5_lib/cjson-aarch64/include
)

# 如果使用Paho MQTT库，需要链接
if(UNIX)
    target_link_libraries(protocol
        ${CMAKE_CURRENT_SOURCE_DIR}/../5_lib/paho.mqtt.c_result/lib/libpaho-mqtt3c.so.1.3
    )
endif()