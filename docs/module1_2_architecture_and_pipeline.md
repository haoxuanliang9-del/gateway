# 模块一（下）：全局架构视图与代码核心生命流程

在上一篇中，我们清楚了这个网关带来的“业务价值”。现在，我们要知道如何通过代码一步步实现它。面试中，你需要画架构图和描述一条数据是怎么从“网卡”流向“MQ”的生命周期的。

本篇我们将介绍这套系统架构，详细展示 C++ 源码是如何与我们的业务理论对应起来的。

---

## 1. 系统整体的分层架构模型

我们可以将冷链 IoT 网关整体分为 **三层** 架构。你可以将这个图牢记在脑海中，在白板面试时画出。

```text
+-----------------------------------------------------------------------------------+
|                        IoT Gateway Code Architecture                              |
+-----------------------+-------------------------+---------------------------------+
|   网络接入层 (Net)    |    业务处理层 (Biz)     |      后端转发层 (Forward)       |
+-----------------------+-------------------------+---------------------------------+
| [EventLoop/Poller]    |                         |                                 |
|  +-----------------+  |  +-------------------+  |                                 |
|  |     Acceptor    |  |  | ProtocolValidator |  |  +---------------------------+  |
|  +--------+--------+  |  +---------+---------+  |  |      TopicRouter        |  |
|           |           |            |            |  +-------------+-------------+  |
|  +--------v--------+  |  +---------v---------+  |                |                |
|  | EventLoopThread |  |  |    RateLimiter    |  |  +-------------v-------------+  |
|  |     (Worker)    |---> |  (Token Bucket)   |---> |    ReliablePublisher      |  |
|  +--------+--------+  |  +---------+---------+  |  | (Retry Queue + State Mac) |  |
|           |           |            |            |  +-------------+-------------+  |
|  +--------v--------+  |  +---------v---------+  |                |                |
|  | TcpConnections  |  |  | GatewayService/   |  |  +-------------v-------------+  |
|  |    (Buffers)    |  |  | MetricsCollector  |  |  |         MqttClient        |  |
|  +-----------------+  |  +-------------------+  |  +---------------------------+  |
|                       |                         |                                 |
+-----------------------+-------------------------+---------------------------------+
          ^                                                        |
          | (TCP: 10KB Frames)                                     | (MQTT over TCP)
+---------+----------+                                  +----------v-----------+
|    IoT Devices     |                                  |   MQTT Broker (EMQX/ |
| (Sensors/Vehicles) |                                  |      RabbitMQ)       |
+--------------------+                                  +----------------------+
```

### 层级职责解析（对标你的最新源码）：

#### 第一层：网络接入层（Net）
负责利用极其微薄的系统资源维系海量闲置连接的生命和数据收发。
- **角色**：Reactor 模型、事件多路复用。
- **核心类名**：`EventLoop`, `Channel`, `TcpServer`, `TcpConnection`, `Acceptor`
- **优化点**：这里我们接入了 `MemoryPoolManager` 对网络 `Buffer` 进行内存复用管理，减少 `malloc` 开销及内存碎片。

#### 第二层：业务处理与保护层（Biz）
负责数据验证、业务安全防线以及系统存活的流控和背压保障。
- **角色**：解码器、参数校验器、连接管理与速率限制器。
- **核心类名**：`GatewayService` (负责控制多级队列挤压 `MAX_CONN_QUEUE_SIZE`), `LengthHeaderCodec` (解包/粘包处理), `ProtocolValidator` (检查版本号和必填字段), `RateLimiter` (令牌桶流控)。
- **监控点**：`MetricsCollector` 的计数统计在这里被激活（拦截数、限流数、等待延迟等）。

#### 第三层：后端分发层（Forward）
负责将清洗和打包后的最终有效指令路由到最终消息总线，且必须极其可靠。
- **角色**：路由分发机、故障容错重传者。
- **核心类名**：`TopicRouter` (通过 `tenantId/msgType/deviceId` 组合发布目标), `MqttForwardHandler` (将 JSON 结合 cJSON_Hooks 发送), `MqttClient` (封装内部状态机与重试机制)。

---

## 2. 数据的全生命周期：从入到出 (源码线索)

很多大厂面试（比如头条/腾讯后端）最爱让你：**“追溯一条数据从网卡进来到最后发给后端 MQ 的生命全貌，必须细化到类名和函数调用时序。”**

现在，我们拿着这份现成项目的代码骨架，来帮你推演标准的 6 个生命阶段：

### 阶段 1：建连与接收 (Net -> IO)
* 客户端设备发起连接，底层的 `Acceptor` 检测到就绪并调用 `accpet()`，将其封装为一个 `TcpConnection`，随后挂载到某个具体的 `EventLoopThread`。
* 当有设备上报数据（如发了一个 32 字节的包），系统底层触发 `Epoll` 可读事件，`Channel` 调用绑定的读回调（`TcpConnection::handleRead`）。
* 网关将这 32 位字节读入当前连接独立的 `inputBuffer_` 中。

### 阶段 2：拆包与清洗 (Codec -> cJSON)
* `GatewayService::onTcpMessage` 被调用，开始处理这个 `Buffer` 数据。
* 调用 `LengthHeaderCodec::decode(buffer)`，它会循环判断如果缓冲区足够一个 `2字节 + Body长度`，则切分出一个完整的网络数据包字符串（解决粘包与半包）。
* 在进入业务逻辑之后（由于 IO 线程需要极速释放），该字符串在 `MqttForwardHandler::processAndForward` 通过挂载池化内存 `cjson_malloc` 的 `cJSON_Parse` 将其转换为业务可用 JSON 对象。

### 阶段 3：多级缓存防雪崩与限流 (Backpressure)
* **全局排队防崩：** 进入 `GatewayService` 的互斥队列中，如果单连接内排队（`connQueue_.size() >= MAX_CONN_QUEUE_SIZE`）或到达全局上限，将采用 FIFO `drop_oldest` 主动丢弃最早期数据腾空间。
* **速率限制阻拦：** 经由 `connRateLimiter_.allow()` 或 `g_deviceRateLimiter` 进行令牌桶消费。如果该设备发包频率过高（触发限流阈值 100/s），网关直接调用 `sendErrorResponse` 用 TCP 返回状态码 `4004 (device rate limited)` 并抛弃该包。

### 阶段 4：协议规整与验证 (ProtocolValidator)
* 进入 `ProtocolValidator::validate(json)` 校验核心业务强制字段（例如 `"ver":1`, `"tenantId"`, `"deviceId"` 不能为空，必须是整数或字符串），若失败则回退 `4001` 等错误报文，告知终端设备重新检查代码！

### 阶段 5：动态路由分配 (TopicRouter)
* 数据完全合规并清理干净后，网关不需要再管内部内容，而是进行分发决策。
* 通过 `TopicRouter::route(meta)` 获得组装好的 `TopicRoute` 对象，比如它会被解析组装为 MQTT Topic `gw/coldchain-a/telemetry/sensor-8800`，同时为其打上相应的 `QoS` 级别。

### 阶段 6：高可靠上报 (MQTT Client)
* 将封装好的信息交由外部的 `MqttClient::publish(topic, payload, qos)`。
* 它是异步非阻塞的。如果当前 MQTT 后端网络因为交换机重置而断开了（不在 `Connected` 状态），`MqttClient` 内部将启动**指数退避重连**逻辑，并将这条宝贵的业务消息扔进内部的一个失败重传队列，等待重连成功后再度尝试发送，实现真正的稳定可用。

---

> 🎯 **行动点检验要求（课后作业体会）：**
> 1. 打开 `GatewayService.cpp`，追踪寻找 `GatewayService::onTcpMessage` 里提到的 `MAX_CONN_QUEUE_SIZE` / `drop_oldest` 那段代码。体会背压在这里是如何实现的？
> 2. 打开 `MqttForwardHandler.cpp`，看看 `MqttForwardHandler::processAndForward` 是如何串联调用 `cJSON_Parse`，然后调用 `ProtocolValidator`，再最后调用 `TopicRouter` 并发送出去的？
> 3. 想想看，为什么在 `cJSON` 初始化的时候，要专门给它注册一个 `hooks = { cjson_malloc, cjson_free }` 绑定到了我们的 `MemoryPoolManager` 而不是用默认的系统 `malloc`？（模块三里我们为你精心准备了这道非常炸裂的高级 C++ 亮点题回答）。
> 
> 这几处源码理解透了，你的第一轮游走就已经成功！