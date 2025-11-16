# MQTT测试程序构建配置

# 设置测试可执行文件
add_executable(mqtt_test mqtt_test.c)

# 添加头文件搜索路径
include_directories(
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/include/protocol
)

# 链接MQTT平台库
if(TARGET protocol)
    target_link_libraries(mqtt_test protocol)
else()
    # 如果protocol目标不存在，则直接链接所需的源文件
    target_link_libraries(mqtt_test
        pthread
        paho-mqtt3a
    )
endif()

# 添加测试到CTest
add_test(NAME mqtt_test COMMAND mqtt_test --mock)

# 设置测试运行目录
set_tests_properties(mqtt_test PROPERTIES
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
)