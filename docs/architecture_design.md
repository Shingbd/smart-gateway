# 嵌入式软件平台架构设计文档

## 1. 架构概述

本文档详细说明Home Gateway项目的软件架构设计，特别是MQTT模块的平台化改造。通过这次改造，我们将MQTT功能进行了抽象，实现了平台无关性、可测试性和可迁移性。

### 1.1 架构目标

- **平台无关性**：核心功能与具体平台实现解耦
- **可测试性**：支持单元测试和模拟环境测试
- **可扩展性**：便于添加新的平台实现
- **向后兼容**：保留原有API接口
- **代码组织**：清晰的模块化结构

## 2. 设计原则

我们采用了SOLID设计原则来指导架构设计：

### 2.1 单一职责原则 (Single Responsibility Principle)

**含义**：一个模块或类应该只负责一项功能

**项目体现**：
- MQTT功能被划分为接口定义、平台实现、模拟实现等不同模块
- 接口层只负责定义契约，实现层只负责具体功能实现
- 测试工具独立于业务代码

### 2.2 开放封闭原则 (Open-Closed Principle)

**含义**：软件实体对扩展开放，对修改关闭

**项目体现**：
- 新增MQTT平台实现只需创建新的实现文件，无需修改现有接口
- 可以在不修改核心代码的情况下替换底层实现

### 2.3 里氏替换原则 (Liskov Substitution Principle)

**含义**：子类应该可以替换父类并保持行为一致性

**项目体现**：
- 真实MQTT客户端和模拟MQTT客户端实现了相同的接口，可以互相替换
- 上层代码可以无缝切换不同的底层实现

### 2.4 接口隔离原则 (Interface Segregation Principle)

**含义**：客户端不应该依赖它不需要的接口

**项目体现**：
- MQTT接口设计精简，只包含必要的功能
- 回调函数分离，客户端可以只实现关心的回调

### 2.5 依赖倒置原则 (Dependency Inversion Principle)

**含义**：高层模块不应该依赖低层模块，两者都应该依赖抽象

**项目体现**：
- 业务代码依赖于MQTT接口而不是具体实现
- 通过依赖注入方式配置具体实现

## 3. MQTT模块架构设计

### 3.1 架构图

```
+----------------+      +-------------------+      +--------------------+
| 应用层代码     | ---> | MQTT兼容层(mqtt.c)| ---> | MQTT平台抽象层    |
| (main.c等)     |      | (保持向后兼容)    |      | (mqtt_platform.h) |
+----------------+      +-------------------+      +--------------------+
                                                       |
                         +----------------------------+----------------------+
                         |                                                     |
                 +--------------+                                     +-------------------+
                 | MQTT实现层   |                                     | MQTT模拟实现层   |
                 |(mqtt_platform.c)|                                 |(mqtt_platform_mock.c)|
                 +--------------+                                     +-------------------+
                         |                                                     |
                 +--------------+                                     +-------------------+
                 | 第三方MQTT   |                                     | 模拟MQTT服务     |
                 | 库(Paho)     |                                     | (用于测试)       |
                 +--------------+                                     +-------------------+
```

### 3.2 目录结构

```
/Home_gateway/
  ├── include/
  │   └── protocol/
  │       ├── mqtt.h             # 原始兼容接口
  │       └── mqtt_platform.h    # 平台抽象层接口定义
  ├── src/
  │   └── protocol/
  │       ├── mqtt.c             # 基于平台层实现的兼容接口
  │       ├── mqtt_platform.c    # 平台抽象层实现（基于Paho MQTT）
  │       └── mqtt_platform_mock.c # 平台抽象层模拟实现
  ├── test/
  │   ├── mqtt_test.c            # MQTT测试程序
  │   └── CMakeLists.txt         # 测试构建配置
  └── docs/
      └── architecture_design.md # 架构设计文档
```

### 3.3 核心组件说明

#### 3.3.1 MQTT平台抽象层接口 (mqtt_platform.h)

这是整个架构的核心，定义了与平台无关的MQTT接口：

- **数据结构**：定义了配置、消息、状态等核心数据结构
- **接口定义**：通过结构体函数指针实现面向对象的接口
- **客户端管理**：提供客户端创建、销毁等生命周期管理功能
- **回调机制**：支持消息接收和状态变更的回调注册

#### 3.3.2 MQTT平台实现 (mqtt_platform.c)

基于第三方Paho MQTT库实现的具体功能：

- **连接管理**：处理MQTT连接、重连、断开等逻辑
- **消息处理**：实现发布和订阅功能
- **线程安全**：确保多线程环境下的安全操作
- **错误处理**：完善的错误处理和恢复机制

#### 3.3.3 MQTT模拟实现 (mqtt_platform_mock.c)

用于测试的模拟实现：

- **本地模拟**：无需真实MQTT代理即可测试
- **消息环回**：发布的消息可以被本地订阅者接收
- **状态模拟**：模拟连接状态变化
- **边界测试**：支持模拟各种异常情况

#### 3.3.4 兼容层 (mqtt.c)

为保持向后兼容性而设计：

- **API保持**：保留原有函数接口
- **内部转换**：将旧API调用转换为平台层调用
- **平滑过渡**：允许新旧代码混合使用

## 4. 接口设计详解

### 4.1 MQTT配置接口

通过`mqtt_config_t`结构体提供灵活的配置选项：

```c
typedef struct {
    const char* broker_address;     // MQTT代理地址
    const char* client_id;          // 客户端ID
    const char* username;           // 用户名（可选）
    const char* password;           // 密码（可选）
    int keepalive_interval;         // 保活间隔（秒）
    int qos_level;                  // 默认QoS级别
    bool clean_session;             // 是否清除会话
} mqtt_config_t;
```

### 4.2 客户端管理接口

提供客户端的创建和销毁功能：

```c
// 创建带配置的MQTT客户端
mqtt_client_t* mqtt_client_create_with_config(const mqtt_config_t* config);

// 创建模拟MQTT客户端（用于测试）
mqtt_client_t* mqtt_client_create_mock(const mqtt_config_t* config);

// 销毁MQTT客户端
void mqtt_client_destroy(mqtt_client_t* client);
```

### 4.3 MQTT操作接口

通过函数指针表定义的核心操作：

```c
typedef struct {
    // 连接到MQTT代理
    int (*connect)(void* instance);
    
    // 断开MQTT连接
    int (*disconnect)(void* instance);
    
    // 发布消息
    int (*publish)(void* instance, const mqtt_message_t* message);
    
    // 订阅主题
    int (*subscribe)(void* instance, const char* topic, int qos);
    
    // 取消订阅
    int (*unsubscribe)(void* instance, const char* topic);
    
    // 获取连接状态
    mqtt_state_t (*get_state)(void* instance);
    
    // 设置消息回调
    void (*set_message_callback)(void* instance, mqtt_message_callback_t callback, void* context);
    
    // 设置状态回调
    void (*set_state_callback)(void* instance, mqtt_state_callback_t callback, void* context);
} mqtt_client_interface_t;
```

## 5. 测试策略

### 5.1 测试工具设计

我们提供了完整的测试工具`mqtt_test.c`，支持以下功能：

- **自动化测试**：可以自动运行一系列测试用例
- **双模式测试**：支持真实MQTT实现和模拟实现测试
- **全面覆盖**：测试连接、发布、订阅等核心功能
- **状态验证**：验证状态转换和回调机制

### 5.2 测试执行方式

```bash
# 运行模拟测试（无需MQTT代理）
./mqtt_test --mock

# 运行真实测试（需要MQTT代理）
./mqtt_test
```

### 5.3 CMake集成

测试已与CMake构建系统集成：

- 自动编译测试程序
- 通过`ctest`运行测试
- 支持IDE中的测试集成

## 6. 最佳实践指南

### 6.1 接口设计建议

- **接口精简**：只定义必要的功能，避免过度设计
- **命名规范**：使用清晰、一致的命名约定
- **文档完善**：为每个接口提供详细注释
- **错误处理**：定义明确的错误码和处理机制

### 6.2 平台抽象层实现建议

- **资源管理**：妥善管理内存和系统资源
- **线程安全**：确保线程安全，特别是在多线程环境中
- **异常处理**：处理边界情况和异常场景
- **性能优化**：考虑性能因素，避免不必要的开销

### 6.3 测试驱动开发

- **先写测试**：在实现功能前先编写测试用例
- **模拟实现**：使用模拟对象隔离依赖
- **覆盖率**：追求高测试覆盖率
- **持续集成**：将测试集成到CI/CD流程中

## 7. 扩展指南

### 7.1 添加新的MQTT实现

要添加新的MQTT实现（例如使用不同的MQTT库），只需：

1. 创建新的实现文件（如`mqtt_platform_new_impl.c`）
2. 实现`mqtt_client_interface_t`接口定义的所有函数
3. 提供客户端创建函数
4. 在需要的地方使用新的实现

### 7.2 自定义测试场景

可以通过扩展测试工具来测试特定场景：

1. 添加新的测试函数
2. 在`run_all_tests`中调用新函数
3. 运行测试验证功能

## 8. 总结

通过平台化改造，我们成功地将MQTT功能从特定实现中抽象出来，实现了以下目标：

1. **解耦**：业务逻辑与具体实现分离
2. **可测试**：支持单元测试和模拟测试
3. **可扩展**：便于添加新的实现
4. **可维护**：代码结构清晰，易于理解和维护
5. **可移植**：降低了平台迁移的难度

这种架构设计不仅适用于MQTT功能，也可以作为嵌入式软件其他模块的设计参考。通过遵循SOLID原则和良好的设计实践，我们可以构建更加健壮、灵活和可维护的软件系统。