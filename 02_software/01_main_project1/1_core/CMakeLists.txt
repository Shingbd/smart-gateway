# 核心设备管理模块
cmake_minimum_required(VERSION 3.10.0)

# 收集核心模块源文件
set(CORE_SOURCES
    device/device_manage.c
)

# 创建核心静态库
add_library(core STATIC ${CORE_SOURCES})

# 设置包含目录
target_include_directories(core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/device
    ${CMAKE_CURRENT_SOURCE_DIR}/../2_untils
    ${CMAKE_CURRENT_SOURCE_DIR}/../2_untils/list
    ${CMAKE_CURRENT_SOURCE_DIR}/../2_untils/log
)