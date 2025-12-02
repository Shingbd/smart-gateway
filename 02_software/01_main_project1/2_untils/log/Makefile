# 高性能日志组件 Makefile
# 使用方法: make all, make demo, make clean

CC = gcc
CFLAGS = -Wall -Wextra -std=c11 -O2 -g
LDFLAGS = -lpthread

# 目录设置
SRC_DIR = .
BUILD_DIR = build
INC_DIR = .

# 源文件
LOGGER_SOURCES = log.c platform_linux.c
DEMO_SOURCES = example_usage.c
HEADERS = log.h platform_linux.h

# 目标文件
LOGGER_OBJECTS = $(LOGGER_SOURCES:%.c=$(BUILD_DIR)/%.o)
DEMO_OBJECTS = $(DEMO_SOURCES:%.c=$(BUILD_DIR)/%.o)

# 库和可执行文件
STATIC_LIB = $(BUILD_DIR)/liblogger.a
DEMO_EXEC = $(BUILD_DIR)/log_demo

# 默认目标
all: $(STATIC_LIB)

# 创建构建目录
$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

# 编译选项
DEBUG_FLAGS = -DDEBUG -O0
RELEASE_FLAGS = -DNDEBUG -O3

# 当前编译模式
BUILD_MODE ?= release
ifeq ($(BUILD_MODE),debug)
    CFLAGS += $(DEBUG_FLAGS)
else
    CFLAGS += $(RELEASE_FLAGS)
endif

# 编译规则
$(BUILD_DIR)/%.o: %.c $(HEADERS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(INC_DIR) -I../.. -c $< -o $@

# 静态库
$(STATIC_LIB): $(LOGGER_OBJECTS)
	ar rcs $@ $^
	@echo "静态库创建完成: $@"

# 示例程序
demo: $(DEMO_EXEC)

$(DEMO_EXEC): $(DEMO_OBJECTS) $(STATIC_LIB)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)
	@echo "示例程序编译完成: $@"

# 运行示例
run-demo: $(DEMO_EXEC)
	@echo "=== 运行日志组件演示程序 ==="
	cd $(BUILD_DIR) && ./log_demo

# 性能测试
perf-test: $(DEMO_EXEC)
	@echo "=== 运行性能测试 ==="
	cd $(BUILD_DIR) && timeout 30s ./log_demo || true

# 内存检查
memcheck: $(DEMO_EXEC)
	@echo "=== 内存泄漏检查 ==="
	cd $(BUILD_DIR) && valgrind --leak-check=full --show-leak-kinds=all ./log_demo

# 代码格式化
format:
	@echo "=== 格式化代码 ==="
	clang-format -i $(LOGGER_SOURCES) $(DEMO_SOURCES) $(HEADERS)

# 静态分析
analyze:
	@echo "=== 静态代码分析 ==="
	cppcheck --enable=all --std=c11 $(LOGGER_SOURCES) $(DEMO_SOURCES)

# 安装头文件和库
install: $(STATIC_LIB)
	@echo "=== 安装日志组件 ==="
	sudo mkdir -p /usr/local/include/logger
	sudo mkdir -p /usr/local/lib
	sudo cp $(HEADERS) /usr/local/include/logger/
	sudo cp $(STATIC_LIB) /usr/local/lib/
	sudo ranlib /usr/local/lib/liblogger.a
	@echo "安装完成"

# 卸载
uninstall:
	@echo "=== 卸载日志组件 ==="
	sudo rm -rf /usr/local/include/logger
	sudo rm -f /usr/local/lib/liblogger.a
	@echo "卸载完成"

# 打包发布
package: $(STATIC_LIB)
	@echo "=== 创建发布包 ==="
	tar -czf logger-component.tar.gz \
		$(LOGGER_SOURCES) $(DEMO_SOURCES) $(HEADERS) \
		Makefile CMakeLists.txt README.md
	@echo "发布包创建完成: logger-component.tar.gz"

# 帮助信息
help:
	@echo "高性能日志组件 Makefile"
	@echo ""
	@echo "使用方法:"
	@echo "  make all          - 编译静态库"
	@echo "  make demo         - 编译示例程序"
	@echo "  make run-demo     - 运行示例程序"
	@echo "  make perf-test    - 运行性能测试"
	@echo "  make memcheck     - 内存泄漏检查"
	@echo "  make format       - 格式化代码"
	@echo "  make analyze      - 静态代码分析"
	@echo "  make install      - 安装到系统"
	@echo "  make uninstall    - 从系统卸载"
	@echo "  make package      - 创建发布包"
	@echo "  make clean        - 清理构建文件"
	@echo "  make help         - 显示此帮助信息"
	@echo ""
	@echo "编译选项:"
	@echo "  BUILD_MODE=debug     - 调试模式编译"
	@echo "  BUILD_MODE=release    - 发布模式编译 (默认)"
	@echo ""
	@echo "示例:"
	@echo "  make demo BUILD_MODE=debug"
	@echo "  make clean all"

# 检查依赖
check-deps:
	@echo "=== 检查依赖 ==="
	@which $(CC) > /dev/null || (echo "错误: 未找到 $(CC)" && exit 1)
	@echo "编译器: $(CC)"
	@$(CC) --version | head -1
	@which valgrind > /dev/null && echo "Valgrind: 已安装" || echo "Valgrind: 未安装"
	@which cppcheck > /dev/null && echo "Cppcheck: 已安装" || echo "Cppcheck: 未安装"

# 代码统计
stats:
	@echo "=== 代码统计 ==="
	@echo "源代码文件:"
	@wc -l $(LOGGER_SOURCES) $(DEMO_SOURCES)
	@echo "头文件:"
	@wc -l $(HEADERS)
	@echo "总计:"
	@cat $(LOGGER_SOURCES) $(DEMO_SOURCES) $(HEADERS) | wc -l

# 生成文档
docs:
	@echo "=== 生成文档 ==="
	doxygen Doxyfile 2>/dev/null || echo "Doxygen未安装，跳过文档生成"

# 测试（如果有测试文件）
test:
	@echo "=== 运行测试 ==="
	@if [ -f test_logger.c ]; then \
		$(CC) $(CFLAGS) -I$(INC_DIR) -I../.. test_logger.c $(LOGGER_SOURCES) -o $(BUILD_DIR)/test_logger $(LDFLAGS); \
		cd $(BUILD_DIR) && ./test_logger; \
	else \
		echo "未找到测试文件 test_logger.c"; \
	fi

# 清理构建文件
clean:
	@echo "=== 清理构建文件 ==="
	rm -rf $(BUILD_DIR)
	rm -f logger-component.tar.gz
	@echo "清理完成"

# 完全清理（包括生成的日志文件）
distclean: clean
	@echo "=== 完全清理 ==="
	rm -f *.log
	rm -f *.log.*
	@echo "完全清理完成"

# 显示构建信息
info:
	@echo "=== 构建信息 ==="
	@echo "编译器: $(CC)"
	@echo "编译选项: $(CFLAGS)"
	@echo "链接选项: $(LDFLAGS)"
	@echo "构建模式: $(BUILD_MODE)"
	@echo "源文件: $(LOGGER_SOURCES)"
	@echo "头文件: $(HEADERS)"
	@echo "构建目录: $(BUILD_DIR)"
	@echo "静态库: $(STATIC_LIB)"
	@echo "示例程序: $(DEMO_EXEC)"

# 声明伪目标
.PHONY: all demo run-demo perf-test memcheck format analyze install uninstall package
.PHONY: help check-deps stats docs test clean distclean info

# 默认目标
.DEFAULT_GOAL := all