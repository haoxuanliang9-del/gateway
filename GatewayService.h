#pragma once
#include <memory>
#include <string>
#include <vector>
#include <deque>
#include <unordered_map>
#include <mutex>
#include <atomic>
#include <chrono>
#include <utility>
#include "TcpConnection.h"
#include "callback.h"
#include "Buffer.h"
#include "MessageHandler.h"
#include "threadpool.h"
#include "RateLimiter.h"
#include "MetricsCollector.h"

class GatewayService {
public:
    GatewayService() = default;
    ~GatewayService() = default;

    // 设置消息处理器
    void setMessageHandler(MessageHandlerPtr handler) {
        messageHandler_ = handler;
    }

    // 设置工作线程池（可选）
    void setThreadPool(ThreadPool* pool) {
        threadPool_ = pool;
    }

    // TCP消息回调（由TcpConnection调用）
    void onTcpMessage(const TcpConnectionPtr& conn, Buffer& buffer);

    // 任务完成后的回调（由处理器完成任务后调用）
    void onMessageProcessed(int fd);
    void onTaskFinished(int fd, double latencyMs, bool success);

    // 清理连接队列（连接关闭时调用）
    void removeConnQueue(int fd);

    // 获取统计信息
    size_t getDroppedMessageCount() const { return droppedMessages_.load(); }
    size_t getActiveQueueCount() const;

private:
    struct MessageContext {
        TcpConnectionPtr conn;
        std::string message;
        std::chrono::steady_clock::time_point enqueueTime;
    };

    struct ConnQueue {
        std::deque<MessageContext> queue;
        bool running = false;
    };

    // 调度下一条消息处理
    void scheduleNextMessage(int fd);
    std::pair<size_t, size_t> queueSnapshot() const;

    MessageHandlerPtr messageHandler_;
    ThreadPool* threadPool_ { nullptr };
    
    // 每连接的消息队列管理
    mutable std::mutex queueMutex_;  // mutable 允许在 const 方法中锁定
    std::unordered_map<int, ConnQueue> connQueues_;

    // 配置参数
    static constexpr size_t MAX_CONN_QUEUE_SIZE = 1024; // 每连接最大队列长度
    static constexpr size_t MAX_GLOBAL_QUEUE_SIZE = 8192; // 全局最大队列长度

    // 统计信息（原子操作，避免锁竞争）
    std::atomic<size_t> droppedMessages_{0};  // 被丢弃的消息总数
    size_t totalQueuedMessages_{0}; // 当前全局排队的消息总数

    // 限速器和指标收集器
    KeyedRateLimiter connRateLimiter_{200.0, 200.0};
    MetricsCollector metrics_;
};