# 网关项目应用场景与完善方案（V1）

## 1. 场景定义（可直接用于简历/面试）

**场景名称：冷链仓储 IoT 数据接入网关**

在冷链仓储场景中，大量温湿度传感器、门磁、震动设备通过 TCP 长连接持续上报数据。网关负责：

1. 统一接入设备上报（TCP）
2. 解析并校验设备协议（长度头 + JSON）
3. 做设备鉴权、字段标准化、路由分发
4. 转发到 MQTT（供告警、看板、存储系统消费）
5. 在高并发下保障系统稳定（背压、限流、失败重试、可观测）

---

## 2. 业务目标（对应你计划采纳的 1/2/3/4）

### G1 协议治理
- 支持消息版本化与向后兼容
- 统一字段规范，避免“脏数据”进入下游
- 提供错误响应（客户端可感知失败原因）

### G2 可靠性
- MQTT 断线自动重连
- 发布失败可重试（受控）
- 明确投递语义（至少一次 / 至多一次）

### G3 背压与限流
- 每连接队列 + 全局队列双层保护
- 连接级和设备级限流
- 队列溢出策略可配置

### G4 可观测
- 输出吞吐、延迟、失败率、丢弃率、连接数等关键指标
- 支持“问题定位”而不是只有日志

---

## 3. 上行业务协议设计（建议）

## 3.1 报文格式
- 传输层：`2字节长度头 + JSON payload`
- 编码：UTF-8
- 单包最大长度：建议 10KB（你当前已有限制）

## 3.2 JSON 示例

```json
{
  "ver": 1,
  "msgType": "telemetry",
  "tenantId": "coldchain-a",
  "deviceId": "sensor-10086",
  "ts": 1734086400123,
  "seq": 1024,
  "data": {
    "temperature": 3.2,
    "humidity": 62.5,
    "doorOpen": false
  },
  "sign": "hmac_sha256_xxx"
}
```

## 3.3 字段规则
- `ver`：协议版本，必填
- `msgType`：如 `telemetry` / `event` / `heartbeat`
- `tenantId`、`deviceId`：必填，用于路由和权限隔离
- `ts`：毫秒时间戳，允许一定时钟偏差（例如 5 分钟）
- `seq`：设备侧递增序号，用于幂等和问题追踪
- `sign`：签名校验字段（可先使用共享密钥 HMAC）

## 3.4 错误响应建议（TCP 回包）
统一响应结构：

```json
{ "code": 4001, "msg": "invalid field: deviceId", "seq": 1024 }
```

建议错误码：
- `4001` 参数校验失败
- `4002` 协议版本不支持
- `4003` 鉴权失败
- `4004` 限流触发
- `5001` 服务繁忙（背压触发）

---

## 4. MQTT 路由与主题设计

## 4.1 路由规则
建议主题格式：

`gw/{tenantId}/{msgType}/{deviceId}`

示例：

`gw/coldchain-a/telemetry/sensor-10086`

## 4.2 投递策略
- `telemetry`：QoS 0（追求吞吐）
- `event/alarm`：QoS 1（强调可靠）
- 可在路由配置中按 `msgType` 指定 QoS

---

## 5. 模块改造方案（结合你当前代码结构）

## 5.1 新增模块

1. `ProtocolValidator`
   - 职责：字段合法性校验、版本检查、时间戳窗口检查、签名校验
   - 输出：`ValidateResult { ok, errCode, errMsg }`

2. `TopicRouter`
   - 职责：根据 `tenantId/msgType/deviceId` 生成 topic 和 QoS
   - 支持规则配置（后续可改为文件热加载）

3. `RateLimiter`
   - 维度：连接级（fd）和设备级（deviceId）
   - 算法：先用令牌桶（实现简单、面试可讲）

4. `MetricsCollector`
   - 记录：接收数、成功转发数、校验失败数、限流数、丢弃数、发布失败数、延迟
   - 输出：先做周期日志，后续可升级 Prometheus

5. `ReliablePublisher`（可并入 `MqttClient`）
   - 处理 MQTT 发布失败重试和重连状态

## 5.2 现有模块改造点

- `GatewayService`
  - 增加处理流水线：`decode -> validate -> rate-limit -> route -> publish`
  - 在失败路径发送错误响应并计数
  - 保留当前“单连接顺序消费”机制

- `MqttClient`
  - 增加连接状态机：`Disconnected/Connecting/Connected`
  - 增加重连策略（指数退避）
  - 统一返回发布结果，便于上层重试与计数

- `MqttForwardHandler`
  - 从“简单转发”升级为“业务处理 + 路由 + 可观测”

---

## 6. 可靠性设计（重点）

## 6.1 MQTT 重连策略
- 初始重连间隔：1s
- 退避倍数：2x
- 最大间隔：30s
- 重连成功后恢复到 1s

## 6.2 发布失败处理
- 重试次数：3 次（可配置）
- 重试队列：有上限（例如 10k）
- 队列满后策略：按消息等级丢弃低优先级数据并计数

## 6.3 明确语义
- telemetry：允许丢失（QoS0 + 限流丢弃）
- alarm/event：尽量不丢（QoS1 + 重试优先）

---

## 7. 背压与限流设计

## 7.1 队列层级
1. 连接级队列（你已实现）
2. 全局待处理队列（新增）

## 7.2 溢出策略（可配置）
- `drop_oldest`（默认）
- `drop_newest`
- `reject_and_reply`（返回 5001）

## 7.3 限流建议
- 连接级：每秒最多 N 条
- 设备级：每秒最多 M 条
- 全局级：每秒最多 K 条

---

## 8. 可观测性指标（最小可用集）

每 5 秒输出一次窗口统计：

- `tcp_msg_in_total`
- `msg_decode_fail_total`
- `msg_validate_fail_total`
- `msg_rate_limited_total`
- `msg_dropped_total`
- `mqtt_publish_success_total`
- `mqtt_publish_fail_total`
- `mqtt_reconnect_total`
- `processing_latency_ms_p50/p95/p99`
- `active_connections`
- `conn_queue_depth_avg/max`

---

## 9. 分阶段实施计划（2~3 周）

## Phase 1（第 1 周）：协议治理 + 路由
- 完成协议字段定义、错误码、错误回包
- 完成 `ProtocolValidator` 与 `TopicRouter`
- 输出：协议文档、联调样例、基础统计日志

## Phase 2（第 2 周）：可靠性
- MQTT 重连 + 发布失败重试
- 区分消息优先级与 QoS 策略
- 输出：故障演练记录（断网/重启 broker）

## Phase 3（第 3 周）：背压限流 + 可观测
- 引入连接级/设备级限流
- 引入全局背压与可配置溢出策略
- 指标化输出（吞吐、延迟、失败率）
- 输出：压测报告（不同并发下数据）

---

## 10. 验收标准（面试可直接引用）

1. **功能正确性**
   - 非法报文可拦截并回错误码
   - 不同消息类型能路由到不同 topic

2. **稳定性**
   - Broker 短时不可用后可自动恢复
   - 高峰流量下系统无崩溃，丢弃行为可观测

3. **性能**
   - 给出固定压测场景下的 QPS 与 p95 延迟
   - 给出限流触发前后的系统行为对比

4. **可运维**
   - 指标能定位问题：是协议错误、限流、MQTT 故障还是线程池饱和

---

## 11. 简历表述模板（可直接改写）

- 设计并实现冷链 IoT 数据接入网关，支持 TCP 长连接设备上报、协议校验、动态 topic 路由及 MQTT 转发。
- 构建网关可靠性机制：MQTT 断线重连、发布失败重试、分级 QoS 策略，提升链路可用性。
- 实现背压与限流体系（连接级/设备级），在高并发场景下通过可配置丢弃策略保障系统稳定。
- 建立网关可观测能力，输出吞吐、延迟、失败率、重连次数等关键指标并用于压测调优。

---

## 12. 你下一步最小落地清单（建议先做）

1. 加 `ProtocolValidator` + 错误回包
2. 加 `TopicRouter`（按 `tenantId/msgType/deviceId`）
3. 给 `MqttClient` 增加重连与发布失败计数
4. 输出 10 个核心指标（日志版）

完成这 4 步后，项目会从“学习型网关”提升到“可面试深挖的工程型网关”。
