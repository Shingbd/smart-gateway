# 核心服务层模块构建脚本
file(GLOB CORE_SRCS *.c)
add_library(core STATIC ${CORE_SRCS})
target_link_libraries(core protocol pthread)
