cmake_minimum_required(VERSION 3.10.0)
project(home_gatway VERSION 0.1.0 LANGUAGES C)

# 设置C标准
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# 设置编译选项
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -Wextra")
set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -g -O0")
# set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -O2 -DNDEBUG")
# CMAKE_BUILD_TYPE=Debug

# 设置运行环境
set(RUN_ENVIRONMENT "tspi" CACHE STRING "Choose run environment: tspi or ubuntu")

if(RUN_ENVIRONMENT STREQUAL "ubuntu")
    set(CMAKE_C_COMPILER "gcc")
    set(MQTT_LIB_PATH ${PROJECT_SOURCE_DIR}/5_lib/paho.mqtt.c_result)
    set(MODBUS_LIB_PATH ${PROJECT_SOURCE_DIR}/5_lib/libmodbus-aarch64)
elseif(RUN_ENVIRONMENT STREQUAL "tspi")
    set(CMAKE_C_COMPILER "aarch64-linux-gnu-gcc")
    set(MQTT_LIB_PATH ${PROJECT_SOURCE_DIR}/5_lib/paho.mqtt.c_result)
    set(MODBUS_LIB_PATH ${PROJECT_SOURCE_DIR}/5_lib/libmodbus-aarch64)
endif()

# 查找线程库
find_package(Threads REQUIRED)

# 设置包含目录
include_directories(
        ${PROJECT_SOURCE_DIR}/1_core
        ${PROJECT_SOURCE_DIR}/1_core/device
        ${PROJECT_SOURCE_DIR}/1_core/thread
        ${PROJECT_SOURCE_DIR}/2_untils
        ${PROJECT_SOURCE_DIR}/2_untils/list
        ${PROJECT_SOURCE_DIR}/2_untils/log
        ${PROJECT_SOURCE_DIR}/3_protocol
        ${PROJECT_SOURCE_DIR}/3_protocol/mqtt
        ${PROJECT_SOURCE_DIR}/3_protocol/zigbee
        ${PROJECT_SOURCE_DIR}/3_protocol/modbus
        ${PROJECT_SOURCE_DIR}/3_protocol/converter
        ${PROJECT_SOURCE_DIR}/4_driver
        ${PROJECT_SOURCE_DIR}/4_driver/usart
        ${PROJECT_SOURCE_DIR}/5_lib/paho.mqtt.c_result/include
        ${PROJECT_SOURCE_DIR}/5_lib/libmodbus-aarch64/include
        ${PROJECT_SOURCE_DIR}/5_lib/cjson-aarch64/include
)

# 添加库目录
link_directories(${MQTT_LIB_PATH}/lib)
link_directories(${MODBUS_LIB_PATH}/lib)

# 设置Paho MQTT库
add_library(paho-mqtt3c STATIC IMPORTED)
set_target_properties(paho-mqtt3c PROPERTIES
    IMPORTED_LOCATION ${MQTT_LIB_PATH}/lib/libpaho-mqtt3c.so.1.3
)

add_library(paho-mqtt3a STATIC IMPORTED)
set_target_properties(paho-mqtt3a PROPERTIES
    IMPORTED_LOCATION ${MQTT_LIB_PATH}/lib/libpaho-mqtt3a.so.1.3
)

# 设置libmodbus库
add_library(modbus STATIC IMPORTED)
set_target_properties(modbus PROPERTIES
    IMPORTED_LOCATION ${MODBUS_LIB_PATH}/lib/libmodbus.so.5.1.0
    INTERFACE_INCLUDE_DIRECTORIES ${MODBUS_LIB_PATH}/include/modbus
)

# 设置cJSON库
add_library(cjson STATIC IMPORTED)
set_target_properties(cjson PROPERTIES
    IMPORTED_LOCATION ${PROJECT_SOURCE_DIR}/5_lib/cjson-aarch64/lib/libcjson.so.1.7.16
    INTERFACE_INCLUDE_DIRECTORIES ${PROJECT_SOURCE_DIR}/5_lib/cjson-aarch64/include
)

# 添加子目录
add_subdirectory(1_core)
add_subdirectory(2_untils)
add_subdirectory(3_protocol)
add_subdirectory(4_driver)

# 收集源文件
file(GLOB_RECURSE CORE_SOURCES "1_core/*.c")
file(GLOB_RECURSE UTILS_SOURCES "2_untils/*.c")
file(GLOB_RECURSE PROTOCOL_SOURCES "3_protocol/*.c")
file(GLOB_RECURSE DRIVER_SOURCES "4_driver/*.c")

# 排除示例文件和测试文件
list(FILTER UTILS_SOURCES EXCLUDE REGEX ".*example_usage\\.c$")
list(FILTER PROTOCOL_SOURCES EXCLUDE REGEX ".*test\\.c$")
list(FILTER PROTOCOL_SOURCES EXCLUDE REGEX ".*converter_example\\.c$")

# 设置所有源文件
set(ALL_SOURCES
    ${CORE_SOURCES}
    ${UTILS_SOURCES}
    ${PROTOCOL_SOURCES}
    ${DRIVER_SOURCES}
)

# 创建主程序可执行文件
add_executable(${PROJECT_NAME} ${ALL_SOURCES})

# 链接库
target_link_libraries(${PROJECT_NAME}
    ${CMAKE_THREAD_LIBS_INIT}
    paho-mqtt3c
    paho-mqtt3a
    modbus
    cjson
    m  # 数学库
    dl  # 动态链接库
    rt  # 实时库
)

# 设置输出目录
set_target_properties(${PROJECT_NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin
)

# 安装规则
install(TARGETS ${PROJECT_NAME}
    RUNTIME DESTINATION bin
)

# 如果是交叉编译环境，设置运行时库路径
if(RUN_ENVIRONMENT STREQUAL "tspi")
    set_target_properties(${PROJECT_NAME} PROPERTIES
        INSTALL_RPATH "/home/sky/paho.mqtt.c_result/lib:/home/sky/libmodbus-aarch64/lib"
        BUILD_WITH_INSTALL_RPATH TRUE
    )
endif()

# 添加自定义目标用于清理
add_custom_target(distclean
    COMMAND ${CMAKE_COMMAND} -E remove_directory ${CMAKE_BINARY_DIR}/CMakeFiles
    COMMAND ${CMAKE_COMMAND} -E remove ${CMAKE_BINARY_DIR}/CMakeCache.txt
    COMMAND ${CMAKE_COMMAND} -E remove ${CMAKE_BINARY_DIR}/cmake_install.cmake
    COMMAND ${CMAKE_COMMAND} -E remove ${CMAKE_BINARY_DIR}/Makefile
    COMMENT "Cleaning build directory"
)

 # 添加自定义目标用于SCP部署到远程服务器
 add_custom_target(deploy
     COMMAND scp ${CMAKE_BINARY_DIR}/bin/${PROJECT_NAME} sky@192.168.2.185:/home/sky/
     COMMENT "Deploying binary to 192.168.2.185:/home/sky"
     VERBATIM
 )

 # 添加自定义目标用于编译并部署
 add_custom_target(build-and-deploy
     COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target ${PROJECT_NAME}
     COMMAND scp ${CMAKE_BINARY_DIR}/bin/${PROJECT_NAME} sky@192.168.2.185:/home/sky/
     COMMENT "Building and deploying binary to 192.168.2.185:/home/sky"
     VERBATIM
 )

 # 设置deploy目标依赖于主程序
 add_dependencies(deploy ${PROJECT_NAME})