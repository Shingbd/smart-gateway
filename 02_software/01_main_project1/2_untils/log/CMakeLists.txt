# 高性能日志组件 CMakeLists.txt

cmake_minimum_required(VERSION 3.10)
project(Logger)

# 设置C标准
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# 添加编译选项
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -Wextra -O2")
set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -g -DDEBUG")

# 源文件
set(LOGGER_SOURCES
    log.c
    platform_linux.c
)

# 头文件
set(LOGGER_HEADERS
    log.h
    platform_linux.h
)

# 创建静态库
add_library(logger STATIC ${LOGGER_SOURCES})

# 设置包含目录
target_include_directories(logger PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../..
)

# 链接pthread库
target_link_libraries(logger pthread)

# 创建示例程序
add_executable(log_demo example_usage.c ${LOGGER_SOURCES})
target_link_libraries(log_demo pthread)

# 设置编译选项
target_compile_options(logger PRIVATE -pthread)
target_compile_options(log_demo PRIVATE -pthread)

# 安装规则
install(TARGETS logger
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)

install(FILES ${LOGGER_HEADERS}
    DESTINATION include/logger
)

# 创建配置文件
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/logger-config.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/logger-config.cmake"
    @ONLY
)

install(FILES "${CMAKE_CURRENT_BINARY_DIR}/logger-config.cmake"
    DESTINATION lib/cmake/logger
)

# 打印配置信息
message(STATUS "Logger component configured:")
message(STATUS "  - Sources: ${LOGGER_SOURCES}")
message(STATUS "  - Headers: ${LOGGER_HEADERS}")
message(STATUS "  - Build type: ${CMAKE_BUILD_TYPE}")