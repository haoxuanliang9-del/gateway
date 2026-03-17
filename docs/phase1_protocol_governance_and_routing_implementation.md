# Phase 1 实施说明：协议治理 + 路由

## 目标
本次改造目标是把网关业务层从“固定主题转发”升级为“可校验、可路由、可回错”的最小可用版本：

1. 协议治理：对上行 JSON 做字段校验与版本校验
2. 路由能力：根据业务字段动态生成 MQTT Topic，并按消息类型选择 QoS
3. 失败可见：协议错误时返回结构化 TCP 错误响应

---

## 变更概览

### 1) 新增协议校验组件 `ProtocolValidator`
新增文件：
- `ProtocolValidator.h`

核心能力：
- 校验消息必须字段：`ver`、`msgType`、`tenantId`、`deviceId`、`ts`、`seq`
- 协议版本控制：当前只接受 `ver=1`
- 输出统一结果：`ValidationResult { ok, code, message, meta }`

错误码策略：
- `4001` 参数/字段非法
- `4002` 协议版本不支持

---

### 2) 新增路由组件 `TopicRouter`
新增文件：
- `TopicRouter.h`

核心能力：
- 主题路由规则：`gw/{tenantId}/{msgType}/{deviceId}`
- topic 安全处理：将 `/ + #` 替换为 `_`
- QoS 策略：
  - `event/alarm` -> `qos=1`
  - 其他 -> `qos=0`

---

### 3) 改造 `MqttForwardHandler`
修改文件：
- `MqttForwardHandler.h`
- `MqttForwardHandler.cpp`

核心改动：
- 从“固定 topic 转发”改为“校验后动态路由转发”
- 处理流程调整为：
  1. `cJSON_Parse`
  2. `ProtocolValidator::validate`
  3. `TopicRouter::route`
  4. 增加 `gw_id`
  5. 发布到 MQTT
- 新增错误回包：`sendErrorResponse`
  - 回包结构：`{"code":xxx,"msg":"...","seq":...}`
  - 使用 `2字节长度头 + JSON` 与现有上行协议保持一致

同时移除了 `MqttForwardHandler` 中对 `GatewayService` 的反向调度调用，避免处理完成通知来源重复，保持由 `GatewayService` 统一驱动队列调度。

---

### 4) 改造 `MqttClient`
修改文件：
- `MqttClient.h`
- `MqttClient.cpp`

核心改动：
- `publish` 新增 `qos` 参数：
  - `void publish(const std::string& topic, const std::string& payload, int qos = 0);`
- 保持跨线程投递逻辑不变，仅把 QoS 透传到 `mosquitto_publish`

---

### 5) 更新 `main.cpp`
修改文件：
- `main.cpp`

核心改动：
- 删除了已废弃的：
  - `mqttHandler->setTopic(...)`
  - `mqttHandler->setGatewayService(...)`

原因：
- topic 已由路由器按消息元数据动态生成
- 队列调度由 `GatewayService` 单点负责

---

## 处理链路（改造后）

1. TCP 收到报文并拆包（`LengthHeaderCodec`）
2. `GatewayService` 入连接队列并调度
3. `MqttForwardHandler` 进行协议校验
4. 校验失败：回错误码给设备端
5. 校验成功：按路由规则生成 topic + qos
6. 发布 MQTT

---

## 兼容性说明

- 仅接受 `ver=1` 的消息；旧格式会收到错误响应
- 回复报文也采用长度头，便于设备端复用同一解码器
- `event/alarm` 类型自动走 `QoS1`，默认消息仍为 `QoS0`

---

## 下一步建议（Phase 2 衔接）

1. 给 `MqttClient` 增加断线重连状态机（指数退避）
2. 给发布失败增加重试/计数
3. 对协议校验增加签名校验（`sign`）
4. 输出协议错误数、路由命中数等指标
