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
include_directories(${PROJECT_SOURCE_DIR}/mqtt)
include_directories(${MQTT_LIB_PATH}/include)

# 添加源文件
file(GLOB MQTT_SRC "${PROJECT_SOURCE_DIR}/mqtt/*.c")
set(MAIN_SOURCES "${PROJECT_SOURCE_DIR}/main.c")
add_library(mqtt ${MQTT_SRC})

add_executable(home_gatway ${MAIN_SOURCES})



target_link_libraries(home_gatway
    mqtt
    ${CMAKE_THREAD_LIBS_INIT}  # 自动链接 pthread 或其他系统线程库
    # ${MQTT_LIB_PATH}/lib/libpaho-mqtt3a.so
    paho-mqtt3a
    # -Wl,-rpath=/home/sky/paho.mqtt.c_result/lib
)

# 设置运行时库路径
set_target_properties(home_gatway PROPERTIES
    INSTALL_RPATH "/home/sky/paho.mqtt.c_result/lib"
    BUILD_WITH_INSTALL_RPATH TRUE
)