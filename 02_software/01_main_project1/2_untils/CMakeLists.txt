# 工具模块
cmake_minimum_required(VERSION 3.10.0)

# 收集工具模块源文件
set(UTILS_SOURCES
    list/list.c
    log/log.c
    log/platform_linux.c
)

# 创建工具静态库
add_library(utils STATIC ${UTILS_SOURCES})

# 设置包含目录
target_include_directories(utils PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/list
    ${CMAKE_CURRENT_SOURCE_DIR}/log
)