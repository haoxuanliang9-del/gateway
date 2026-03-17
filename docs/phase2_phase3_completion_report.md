# Phase 2 + Phase 3 完成说明

本次在已完成 `Phase 1（协议治理 + 路由）` 的基础上，继续完成了 `Phase 2（可靠性）` 与 `Phase 3（背压限流 + 可观测）` 的代码落地。

---

## Phase 2：可靠性增强（MQTT）

### 改造文件
- `MqttClient.h`
- `MqttClient.cpp`

### 关键能力
1. **断线重连（指数退避）**
   - 初始重连间隔 1s，失败后按 2x 递增，最大 30s
   - 首次使用 `mosquitto_connect`，后续使用 `mosquitto_reconnect`

2. **发布失败重试队列（内存队列）**
   - 新增待发布队列 `pendingPublishes_`
   - 单条消息默认最多重试 3 次
   - 队列上限 `MAX_PENDING_PUBLISH=10000`

3. **连接状态维护与自动恢复**
   - 读写/心跳循环失败时自动标记断开并进入重连流程
   - 重连成功后自动冲刷 pending 队列

4. **可靠性运行指标（日志）**
   - 每 5 秒输出：连接状态、pending 长度、发布成功/失败数、重连次数

---

## Phase 3：背压限流 + 可观测

### 新增文件
- `RateLimiter.h`
- `MetricsCollector.h`

### 改造文件
- `GatewayService.h`
- `GatewayService.cpp`
- `MqttForwardHandler.cpp`

### 关键能力

#### 1) 背压：连接队列 + 全局队列双层保护
- 保留连接级队列上限 `MAX_CONN_QUEUE_SIZE`
- 新增全局待处理消息上限 `MAX_GLOBAL_QUEUE_SIZE=8192`
- 队列满时执行丢弃并计数（保护进程不被打爆）

#### 2) 限流：连接级 + 设备级
- 连接级限流：`GatewayService` 使用 `KeyedRateLimiter` 按 fd 限流
- 设备级限流：`MqttForwardHandler` 在协议校验通过后按 `deviceId` 限流
- 触发设备级限流时返回错误码：`4004`

#### 3) 可观测：核心指标采集
- `GatewayService` 采集：
  - received / accepted / dropped / rateLimited / processed / processErr
  - 平均处理延迟（从入队到处理结束）
  - 活跃连接数与全局排队长度
- 周期打印窗口指标，便于快速定位吞吐瓶颈和过载点

#### 4) 单连接顺序处理保持不变
- 仍由 `GatewayService` 统一调度每连接消息队列
- 增加任务完成回调 `onTaskFinished`，在回调中更新指标后再调度下一条

---

## 当前三阶段结果汇总

### Phase 1（已完成）
- `ProtocolValidator` 协议字段校验与版本控制
- `TopicRouter` 动态 topic 路由与 QoS 策略
- 标准化错误回包（长度头 + JSON）

### Phase 2（本次完成）
- MQTT 自动重连 + 指数退避
- 发布失败重试队列
- MQTT 运行可靠性指标

### Phase 3（本次完成）
- 连接级 + 全局背压保护
- 连接级 + 设备级限流
- 指标采集与周期输出（吞吐/延迟/丢弃/限流）

---

## 后续可继续增强（可选）

1. 把路由规则和限流阈值改成配置化热更新
2. 将指标接 Prometheus，替换 stdout 日志
3. 为重试队列增加优先级（event/alarm 优先于 telemetry）
4. 增加压测脚本并沉淀性能基线（QPS、p95、丢弃率）
