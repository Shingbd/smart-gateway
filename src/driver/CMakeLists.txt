# 驱动层模块构建脚本
file(GLOB DRIVER_SRCS *.c)  # 遍历所有.c源码文件
add_library(driver STATIC ${DRIVER_SRCS})  # 生成静态库
target_link_libraries(driver pthread)  # 链接依赖库
