# 将单线程单Reactor改造为 多Reactor + 线程池 — 改造总结

简短说明
- 目标：把原来单线程（一个 EventLoop）负责 accept + IO 的结构，拆分为：1 个主 Reactor（负责 accept） + N 个子 Reactor（每个子 Reactor 一个 EventLoop 运行在线程中）以提高并发 IO 能力，并配合线程池/任务入队机制确保跨线程调用安全。

我做了哪些改动（文件 & 要点）
- 新增
  - `EventLoopThread.h` / `EventLoopThread.cpp`  
    - 每个线程内创建一个 `EventLoop`，并通过条件变量把 `EventLoop*` 返回给创建者。
  - `EventLoopThreadPool.h` / `EventLoopThreadPool.cpp`  
    - 管理若干 `EventLoopThread`，提供 `start()` 与轮询分配 `getNextLoop()`。
- 修改
  - `EventLoop.h` / `EventLoop.cpp`
    - 增加跨线程唤醒：使用 `eventfd`（`wakeupFd_` + `wakeupChannel_`），实现 `wakeup()` / `handleWakeup()`。
    - 引入 pending 回调队列：`queueInLoop()` / `runInLoop()` / `doPendingFunctors()`，以及线程归属检测 `isInLoopThread()`。
    - 在 `loop()` 中在处理完 epoll 事件后执行 `doPendingFunctors()`。
  - `TcpServer.h` / `TcpServer.cpp`
    - 集成 `EventLoopThreadPool`，增加 `setThreadNum(int)`。
    - accept 到的新连接通过 `threadPool_->getNextLoop()` 轮询分配到某个子 EventLoop，然后在该 ioLoop 上执行 `connectEstablished()`（通过 `runInLoop`）。
    - 主 Reactor 仍负责 `Acceptor` 与连接集合的管理（连接清理通过主 loop 协调）。
  - `TcpConnection.h` / `TcpConnection.cpp`
    - 增加 `EventLoop* getLoop()`。
    - `send()` 支持线程安全：如果当前不在所属 EventLoop 中，使用 `runInLoop()` 将发送封到 ioLoop 执行。
    - connect 建立/销毁确保在其所属 EventLoop 中执行（connectEstablished 在 ioLoop 执行；销毁通过 queueInLoop/主 loop 协调）。
  - `Channel` 与 `Acceptor` 的核心接口保持不变（`update()` / `remove()` 被用来在对应 EventLoop 的 epoll 中操作）。
- 其它
  - 修复了编译兼容：替换 `std::make_unique` 为 `std::unique_ptr<...>(new ...)` 以兼容 C++11（根据项目编译设置）。

关键设计点（为什么这么改）
- 主/子职责分离：主 Reactor 只做 accept（低延迟响应新连接）；子 Reactor 负责 IO（读写、定时器、回调）。这样避免 accept 带来的阻塞影响所有 IO。
- 轮询分配：用简单轮询（`getNextLoop()`）把连接分发到各子 Reactor，常见且低开销。后续可替换为更复杂的策略（hash、连接计数等）。
- 跨线程任务安全：通过 `eventfd` 唤醒并在目标 EventLoop 上执行 pending 回调，避免在非所属线程直接操作 epoll 或 socket 状态。
- 定时器/时间轮保持：原有时间轮逻辑保留，并在每个 EventLoop 中定期驱动。

如何配置与运行
- 在 `main.cpp` 中设置子 Reactor 数量：
  - `server.setThreadNum(numThreads);`  
  - 建议：`numThreads = std::max(1, cpu_cores - 1)`，或根据负载调优。
- 单线程退化：`numThreads = 0` 表示不启用子 Reactor（兼容原有行为）。
- 编译：已在本地完成一次编译验证（解决了 make_unique 问题）。

注意与后续改进建议
- 平衡策略：当前为轮询，遇到长连接/慢客户端时可引入基于连接数或权重的分配。
- 优雅停机：需要确保 EventLoopThreadPool 在退出时正确停止所有 EventLoop（当前实现调用了 loop.quit() 并 join，建议进一步完善资源回收顺序）。
- 连接迁移：如果实现热迁移（把已有连接从一个 ioLoop 移到另一个），需小心 socket/epoll 移除与重注册以及 pending 回调一致性。
- 错误和异常处理：补充更多健壮处理（socket 错误、epoll_ctl 失败、内存池异常等）。
- 性能观测：建议增加 per-thread 统计（连接数、处理耗时）以便更好地调优线程数和调度策略。

总结（一句话）
- 本次改造把 accept 与 IO 解耦，使用 EventLoopThreadPool 提供 N 个子 Reactor，并通过 eventfd + pending 回调队列保证跨线程操作安全，从而显著提高并发 IO 能力并保持 API 的向后兼容。

如需，我可以：
- 生成一份 UML/流程图（mermaid）描述线程/事件流；
- 把文档写入仓库 `docs/` 并提交一个示例 PR；
- 把轮询调度改为连接数最少调度，并添加 per-thread metrics。