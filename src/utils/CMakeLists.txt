# 应用层模块构建脚本
file(GLOB APP_SRCS *.c)
add_library(common STATIC ${APP_SRCS})
# 链接日志、Web服务等依赖库
target_link_libraries(common core)
