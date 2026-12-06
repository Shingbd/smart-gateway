# MQTT 约定级设备自动发现（Home Assistant MQTT Discovery）

## 方案选型：为什么选 Home Assistant MQTT Discovery

- **生态与现网契合**：仓库现有 MQTT 主流程已使用 `zigbee2mqtt` 主题与 `cJSON`，而 Zigbee2MQTT / ESPHome / Tasmota 等主流设备均原生遵循 Home Assistant MQTT Discovery 约定，零额外协议栈依赖。
- **模型直接映射**：HA 的 `component`（`light`/`switch`/`sensor`/`number`/`select`）可直接映射到现网 `device_type_t`（`SWITCH`/`SENSOR`/`NUMBER`/`MODE`），比 Homie 的多主题节点树更薄、更易在回调中单包完成解析与入表。
- **范围边界**：本模块仅覆盖 MQTT 约定层自动发现；Modbus / Zigbee 保持原有显式注册路径，零改动。

## 核心路径

| 环节 | 关键文件 | 说明 |
| --- | --- | --- |
| 订阅接线 | `1_core/main.c` | `mqtt_service` 连接后调用 `mqtt_discovery_subscribe()` 默认订阅 `homeassistant/+/+/config`（QoS 1） |
| 轻量解析 | `3_protocol/mqtt/mqtt_discovery.c` | MQTT 回调先做无分配主题前缀过滤，再按 `payload_len` 有界拷贝并用 `cJSON` 提取 `unique_id`/`name`/`device`/`state_topic`/`command_topic` |
| 幂等入表 | `1_core/device/device_manage.c` | `device_manager_upsert_discovered()` 在 `pthread_mutex_t` 保护下按 `unique_id` 去重：首次分配内部 ID 入表在线，重复发现原地刷新元数据与时间戳 |
| 离线处理 | `1_core/device/device_manage.c` + `mqtt_discovery.c` | 常规离线沿用现有 60s 心跳超时；收到 HA 空 retained config payload 时显式置 `DEVICE_STATE_OFFLINE` |
| 独立单测 | `3_protocol/mqtt/mqtt_discovery_test.c` | 不依赖真实 broker，覆盖订阅接线、灯/传感器解析、同 ID 去重、非法包防御及多线程并发验证 |

## 面试怎么讲（15 秒口述 + 追问要点）

**15 秒核心讲法：**

> 网关设备自动发现我采用了 **Home Assistant MQTT Discovery** 约定层方案：网关连上 Broker 后默认订阅 `homeassistant/+/+/config`；新设备上线发一条标准 JSON 配置消息，MQTT 回调里只做轻量主题校验和 `cJSON` 解析（不做任何慢 I/O），随后调用设备管理器的幂等 `upsert` 接口在互斥锁保护下自动入表上线；同一 `unique_id` 重复上报只原地更新元数据和时间戳、不重复建节点，离线则沿用现有 60 秒超时检查并兼容空 payload 显式离线。

**常见追问一句话备答：**
- **为什么不在回调里直接做数据库/网络 I/O？** Paho 回调运行在网络 I/O 线程，慢操作会阻塞收发和心跳保活，所以回调只做内存级 JSON 解析 + 短临界区加锁入表。
- **重复 discovery 怎么保证不双份？** 以 HA 的 `unique_id`（精确字符串匹配，避免哈希碰撞）为主键，在设备表 `pthread_mutex_t` 临界区内原子完成“查找 + 更新或插入”。
- **为什么只做 MQTT 不做 Modbus/Zigbee 扫描？** Modbus 轮询全地址段慢且易冲突，Zigbee 配网依赖协调器硬件栈；个人网关先以 MQTT 约定层把“发现→解析→去重入表→生命周期”主链路跑通最清晰。

## 本地自检命令（无需真实 Broker）

```bash
cd 02_software/01_main_project1
gcc -std=c11 -Wall -Wextra -Werror -pthread -g \
    -I1_core/device -I2_untils/list -I2_untils/log -I3_protocol/mqtt \
    -I5_lib/cjson-aarch64/include \
    3_protocol/mqtt/mqtt_discovery_test.c \
    3_protocol/mqtt/mqtt_discovery.c \
    1_core/device/device_manage.c \
    2_untils/list/list.c \
    /usr/lib/x86_64-linux-gnu/libcjson.so.1 \
    -o /tmp/mqtt_discovery_test && /tmp/mqtt_discovery_test
```

## 已知限制

- 仅映射核心 HA component：`light`/`switch` → `SWITCH`，`sensor`/`binary_sensor` → `SENSOR`，`number` → `NUMBER`，`select`/`climate` → `MODE`；其余类型（如 `camera`/`vacuum`）显式返回 `UNSUPPORTED_COMPONENT`。
- 单条 discovery payload 上限为 2048 字节，且要求提供非空 `unique_id`（或 `uniq_id`）作为去重主键。
- 仅实现 MQTT 约定层发现，不包含 Modbus 地址扫描、Zigbee permit join 或待确认（pending）审批 UI。
