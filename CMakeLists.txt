cmake_minimum_required(VERSION 3.10.0)
project(home_gatway VERSION 0.1.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)

set(RUN_ENVIRONMENT "tspi")# 选择运行环境 tspi or ubuntu
if(RUN_ENVIRONMENT STREQUAL "ubuntu")
    set(CMAKE_C_COMPILER "gcc")
    set(MQTT_LIB_PATH /home/sky/tspi_sdk/lib/dl/paho.mqtt.c_result)
    link_directories(${MQTT_LIB_PATH}/lib)
elseif(RUN_ENVIRONMENT STREQUAL "tspi")
    set(CMAKE_C_COMPILER "aarch64-linux-gnu-gcc")
    set(MQTT_LIB_PATH /home/sky/tspi_sdk/lib/dl/paho.mqtt.c_result)
    link_directories(${MQTT_LIB_PATH}/lib)
endif()

find_package(Threads REQUIRED)


# 添加头文件搜索路径
include_directories(
     ${PROJECT_SOURCE_DIR}/include
     ${PROJECT_SOURCE_DIR}/include/driver
     ${PROJECT_SOURCE_DIR}/include/protocol
     ${PROJECT_SOURCE_DIR}/include/core
     ${PROJECT_SOURCE_DIR}/include/app
     ${PROJECT_SOURCE_DIR}/include/common
 )


# 添加源文件
add_subdirectory(src/driver)
add_subdirectory(src/protocol)
add_subdirectory(src/core)
add_subdirectory(src/app)
add_subdirectory(src/common)

# 添加测试目录
enable_testing()
add_subdirectory(test)

#连接外部库
link_directories(${PROJECT_SOURCE_DIR}/lib)



add_executable(home_gatway src/main.c
        include/core/device_manage.h)

# 在Linux中，依赖库应在使用它的库之前链接
target_link_libraries(home_gatway
    app       # 应用库
    protocol  # 包含MQTT实现的协议库
    core      # 核心库
    driver    # 驱动库
    common    # 公共库
    ${CMAKE_THREAD_LIBS_INIT}  # 自动链接 pthread 或其他系统线程库
    paho-mqtt3a  # MQTT客户端库
)

# 设置运行时库路径
set_target_properties(home_gatway PROPERTIES
    INSTALL_RPATH "/home/sky/paho.mqtt.c_result/lib"
    BUILD_WITH_INSTALL_RPATH TRUE
)