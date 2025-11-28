cmake_minimum_required(VERSION 3.10.0)
project(home_gatway VERSION 0.1.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)

set(RUN_ENVIRONMENT "tspi")# 选择运行环境 tspi or ubuntu
if(RUN_ENVIRONMENT STREQUAL "ubuntu")
    set(CMAKE_C_COMPILER "gcc")
    set(MQTT_LIB_PATH ${PROJECT_SOURCE_DIR}/03_lib/paho.mqtt.c_result)
    link_directories(${MQTT_LIB_PATH}/lib)
elseif(RUN_ENVIRONMENT STREQUAL "tspi")
    set(CMAKE_C_COMPILER "aarch64-linux-gnu-gcc")
    set(MQTT_LIB_PATH ${PROJECT_SOURCE_DIR}/03_lib/paho.mqtt.c_result)
    link_directories(${MQTT_LIB_PATH}/lib)
endif()

find_package(Threads REQUIRED)


# 添加头文件搜索路径
include_directories(
     ${PROJECT_SOURCE_DIR}/01_inc
     ${PROJECT_SOURCE_DIR}/01_inc/driver
     ${PROJECT_SOURCE_DIR}/01_inc/protocol
     ${PROJECT_SOURCE_DIR}/01_inc/core
     ${PROJECT_SOURCE_DIR}/01_inc/app
        ${PROJECT_SOURCE_DIR}/01_inc/utils
        ${PROJECT_SOURCE_DIR}/03_lib/paho.mqtt.c_result/include

 )


# 添加源文件
add_subdirectory(02_src/driver)
add_subdirectory(02_src/protocol)
add_subdirectory(02_src/core)
add_subdirectory(02_src/utils)



#连接外部库
link_directories(${PROJECT_SOURCE_DIR}/03_lib/paho.mqtt.c_result/lib)



add_executable(home_gatway 02_src/main.c)

# 在Linux中，依赖库应在使用它的库之前链接
target_link_libraries(home_gatway
    protocol  # 包含MQTT实现的协议库
    core      # 核心库
    driver    # 驱动库
    utils    # 公共库
    ${CMAKE_THREAD_LIBS_INIT}  # 自动链接 pthread 或其他系统线程库
    paho-mqtt3a  # MQTT客户端库
)

# 设置运行时库路径
set_target_properties(home_gatway PROPERTIES
    INSTALL_RPATH "/home/sky/paho.mqtt.c_result/lib"
    BUILD_WITH_INSTALL_RPATH TRUE
)