# 慢客户端检测与防护机制

## 概述

本文档说明网关系统中针对慢客户端（读写速度慢或恶意客户端）的检测与防护机制，防止资源耗尽并保证系统稳定性。

## 问题背景

### 为什么需要慢客户端防护？

即使南向（TCP）只接收数据、不主动发送，慢客户端或恶意客户端仍可能导致以下资源耗尽问题：

1. **队列积压**：业务处理速度 < 消息到达速度时，per-connection 队列会无限增长
2. **内存耗尽**：大量连接 × 大队列 = 内存爆炸
3. **CPU 资源**：大量小包频繁到达会占用 CPU 进行拆包和调度
4. **文件描述符耗尽**：恶意客户端可能建立大量连接占用 fd
5. **线程池饱和**：任务队列被慢客户端消息占满，影响正常客户端

### 核心风险点

- `shared_ptr` 保证对象存活，但不防止队列/缓冲无限增长
- 没有限流和背压机制时，系统会被慢客户端拖垮
- fd 重用问题：连接关闭后若队列未清理，可能错发到新连接

---

## 实施的防护机制

### 1. Per-Connection 队列上限

**位置**：`GatewayService.h` / `GatewayService.cpp`

**实现**：
```cpp
static constexpr size_t MAX_CONN_QUEUE_SIZE = 1024; // 每连接最大队列长度
```

**策略**：
- 当某连接的消息队列达到 1024 条时，触发防护
- 采用 **FIFO 丢弃策略**：丢弃最旧的消息，为新消息腾出空间
- 记录告警日志并更新统计计数器

**为什么选择 1024？**
- 假设平均每条消息 1KB，1024 条消息 = 1MB 内存/连接
- 1000 个连接 × 1MB = 1GB 内存上限（可控）
- 可根据实际场景调整（高频小包可调大，低频大包可调小）

**代码逻辑**：
```cpp
if (connQueue.queue.size() >= MAX_CONN_QUEUE_SIZE) {
    // 丢弃最旧的消息（队头）
    connQueue.queue.pop_front();
    dropped++;
    std::cerr << "[WARN] Connection " << fd 
              << " queue full (limit=" << MAX_CONN_QUEUE_SIZE 
              << "), dropped oldest message\n";
}
```

**其他可选策略**：
- **丢弃新消息**：保留老消息，适用于顺序敏感场景
- **直接断开连接**：对极慢客户端采取强制措施
- **限流**：暂停该连接的读取（`channel_->disableReading()`）

---

### 2. 连接关闭时队列清理

**位置**：`main.cpp` 的 `connectionCallback` + `GatewayService::removeConnQueue`

**问题**：
- 连接关闭后，如果不清理队列，会导致：
  1. 内存泄漏（队列和消息占用内存不释放）
  2. fd 重用风险（OS 可能把同一个 fd 分配给新连接，导致错误路由）

**实现**：
```cpp
// main.cpp 连接回调
server.setConnectionCallback([&service](const TcpConnectionPtr& conn) {
    if (conn->connected()) {
        // 连接建立
    } else {
        // 连接断开时清理队列
        service.removeConnQueue(conn->fd());
    }
});
```

```cpp
// GatewayService.cpp
void GatewayService::removeConnQueue(int fd) {
    std::lock_guard<std::mutex> lock(queueMutex_);
    auto it = connQueues_.find(fd);
    if (it != connQueues_.end()) {
        size_t remaining = it->second.queue.size();
        if (remaining > 0) {
            std::cout << "[INFO] Removing connection " << fd 
                      << " queue with " << remaining 
                      << " pending messages\n";
        }
        connQueues_.erase(it);
    }
}
```

**关键点**：
- 在连接 **真正断开** 时调用（`connected() == false`）
- 线程安全（持锁操作）
- 记录剩余消息数（用于监控和调试）

---

### 3. 统计与监控

**位置**：`GatewayService.h`

**实现**：
```cpp
std::atomic<size_t> droppedMessages_{0};  // 被丢弃的消息总数

size_t getDroppedMessageCount() const { return droppedMessages_.load(); }
size_t getActiveQueueCount() const;  // 当前活跃队列数
```

**用途**：
- `droppedMessages_`：统计系统启动以来丢弃的消息总数，用于评估系统压力
- `getActiveQueueCount()`：当前活跃连接队列数，用于监控连接数

**监控建议**：
- 定期输出统计信息（可在监控线程或定时器中调用）
- 告警阈值：如丢弃率 > 1%，或活跃队列数 > 10000
- 结合系统指标：CPU、内存、线程池队列长度

**示例（可添加到 main.cpp）**：
```cpp
// 定期输出统计（可选）
loop.runEvery(10.0, [&service]() {
    std::cout << "[STATS] Active queues: " << service.getActiveQueueCount()
              << ", Dropped messages: " << service.getDroppedMessageCount() << std::endl;
});
```

---

## 锁粒度优化

### 问题

原实现在持有 `queueMutex_` 时调用外部代码（如 `scheduleNextMessage`），可能导致：
- 死锁风险（如果外部代码需要其他锁）
- 性能下降（长时间持锁阻塞其他线程）

### 改进

**onTcpMessage**：
- 只在锁内做队列修改（push、检查 running 标志）
- 释放锁后再调用 `scheduleNextMessage`

**scheduleNextMessage**：
- 在锁内快速弹出消息并设置 `running = true`
- 释放锁后再提交到线程池或执行 handler

**关键代码模式**：
```cpp
bool needSchedule = false;
{
    std::lock_guard<std::mutex> lock(queueMutex_);
    // ... 快速修改队列状态 ...
    if (!connQueue.running && !connQueue.queue.empty()) {
        needSchedule = true;
    }
}
// 锁外执行调度
if (needSchedule) {
    scheduleNextMessage(fd);
}
```

---

## 其他防护措施（可选/未来扩展）

### 1. 输入速率限流

**场景**：客户端发送速度过快（如每秒上千条小消息）

**方案**：
- 为每连接维护一个令牌桶或滑动窗口计数器
- 超过速率阈值时暂停读取（`channel_->disableReading()`）或断开连接

### 2. 消息大小校验

**现状**：已在 `LengthHeaderCodec::decode` 中检查最大长度（10240 字节）

**增强**：
- 记录超限次数，多次违规则断开连接
- 对总字节数做限流（如每秒不超过 10MB/连接）

### 3. 写超时检测（如果未来支持主动 send）

**场景**：客户端读取速度慢导致 `outputBuffer_` 积压

**方案**：
- 在 `TcpConnection::send` 中实现 high/low water mark
- `outputBuffer_` 超过 64KB 时暂停读取（背压）
- 超过 8MB 时断开连接或清空缓冲

### 4. 连接数限制

**方案**：
- 在 `TcpServer::newConnection` 中检查当前连接数
- 超过上限（如 10000）时拒绝新连接并记录日志

### 5. 优雅关闭与资源释放

**场景**：服务器停机时有大量待处理任务

**方案**：
- 停止 accept 新连接
- 等待线程池 drain（或设置超时）
- 清理所有队列并关闭连接

---

## 测试与验证

### 1. 慢客户端模拟

**工具**：自定义客户端或 `tc` 限速

**测试场景**：
- 客户端快速发送大量消息（超过 1024 条）
- 观察队列是否触发丢弃策略
- 检查统计计数器是否正确

### 2. fd 重用测试

**步骤**：
1. 建立连接 A（fd=10），发送消息入队
2. 断开连接 A
3. 立即建立新连接 B（可能复用 fd=10）
4. 检查队列是否已清理，新消息不会错误路由到旧队列

### 3. 并发压力测试

**工具**：`wrk` / `ab` / 自定义脚本

**指标**：
- QPS、延迟、错误率
- 队列长度分布、丢弃率
- 内存/CPU 使用率

### 4. 故障注入

**场景**：
- 模拟线程池饱和（大量慢任务）
- 模拟内存不足（降低进程内存限制）
- 观察系统是否正确降级并恢复

---

## 监控指标建议

| 指标 | 含义 | 告警阈值（建议） |
|------|------|------------------|
| `droppedMessages_` | 累计丢弃消息数 | 丢弃率 > 1% |
| `getActiveQueueCount()` | 活跃连接队列数 | > 10000 |
| 单队列长度 | 某连接队列长度 | 持续接近 1024 |
| 线程池队列长度 | 待处理任务数 | > 5000 |
| CPU/内存使用率 | 系统资源 | CPU > 80%, Mem > 90% |
| 连接数 | 当前 TCP 连接数 | > 系统 ulimit |

---

## 配置建议

### 根据业务场景调整

| 场景 | MAX_CONN_QUEUE_SIZE | 丢弃策略 | 其他 |
|------|---------------------|----------|------|
| 低频大消息（IoT 传感器） | 256 ~ 512 | FIFO 丢弃 | 监控队列积压 |
| 高频小消息（实时数据流） | 2048 ~ 4096 | 丢弃或限流 | 增加线程池大小 |
| 关键业务（不能丢消息） | 8192 | 暂停读取（背压） | 持久化队列 |
| 资源受限（嵌入式） | 128 ~ 256 | 断开慢客户端 | 严格限流 |

### 系统级调优

```bash
# 提升文件描述符限制
ulimit -n 65535

# 调整 TCP 参数
sysctl -w net.core.somaxconn=4096
sysctl -w net.ipv4.tcp_max_syn_backlog=4096
```

---

## 总结

### 实施的核心机制

1. ? **Per-Connection 队列上限（1024）**：防止单连接无限积压
2. ? **FIFO 丢弃策略**：保护系统整体资源
3. ? **连接关闭队列清理**：避免内存泄漏和 fd 重用问题
4. ? **统计与监控**：可观测性，便于调优和告警
5. ? **锁粒度优化**：提高并发性能，避免死锁

### 为什么这样做？

- **生命周期 vs 线程归属**：shared_ptr 解决对象存活，但不能防止资源无限增长
- **防御性编程**：即使南向只接收数据，慢/恶意客户端仍可能拖垮系统
- **可观测性**：统计和日志是发现问题、评估系统健康度的基础
- **可扩展性**：为未来添加限流、背压、主动 send 等功能预留接口

### 后续优化方向

- [ ] 添加速率限流（令牌桶/滑动窗口）
- [ ] 实现输出缓冲高/低水位（如果支持主动 send）
- [ ] 连接数上限与拒绝策略
- [ ] 监控指标可视化（Prometheus + Grafana）
- [ ] 优雅停机与资源清理
- [ ] 压测与性能基准

---

## 参考

- [muduo 网络库设计](https://github.com/chenshuo/muduo)
- [高性能网络编程最佳实践](https://www.kernel.org/doc/Documentation/networking/)
- [Reactor 模式与背压控制](https://www.reactivemanifesto.org/)

---

**文档版本**：v1.0  
**最后更新**：2024  
**维护者**：Gateway Team
