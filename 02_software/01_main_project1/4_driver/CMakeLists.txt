# 驱动模块
cmake_minimum_required(VERSION 3.10.0)

# 收集驱动模块源文件
set(DRIVER_SOURCES
    usart/usart.c
)

# 创建驱动静态库
add_library(driver STATIC ${DRIVER_SOURCES})

# 设置包含目录
target_include_directories(driver PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/usart
    ${CMAKE_CURRENT_SOURCE_DIR}/../2_untils
)

# 如果是Linux环境，可能需要链接一些系统库
if(UNIX)
    target_link_libraries(driver rt)  # 实时扩展库
endif()