# 协议层模块构建脚本
# 明确列出需要的源文件，排除旧的MQTT实现
set(PROTOCOL_SRCS
    mqtt.c
    mqtt_platform.c
    mqtt_platform_mock.c
    # 排除旧的MQTT实现文件
    # MQTTAsync_publish.c
    # MQTTAsync_subscribe.c
)
add_library(protocol STATIC ${PROTOCOL_SRCS})

# 只链接必要的外部库，移除对driver的依赖以避免潜在的循环依赖问题
# 统一使用与主程序相同的MQTT库版本
# 只添加真正需要的依赖，避免不必要的链接
target_link_libraries(protocol 
    ${CMAKE_THREAD_LIBS_INIT}
    paho-mqtt3a
)
