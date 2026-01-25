#include "GatewayService.h"
#include <iostream>
#include <memory>
#include "Codec.h"

namespace {
	struct MessageTaskContext {
		MessageHandlerPtr handler;
		TcpConnectionPtr conn;
		std::string message;
		GatewayService* service;
		int fd;
	};

	void executeMessageTask(void* arg) {
		std::unique_ptr<MessageTaskContext> ctx(static_cast<MessageTaskContext*>(arg));
		try {
			if (ctx->handler) {
				ctx->handler->handleMessage(ctx->conn, ctx->message);
			}
		}
		catch (const std::exception& e) {
			std::cerr << "Exception in executeMessageTask: " << e.what() << std::endl;
		}
		catch (...) {
			std::cerr << "Unknown exception in executeMessageTask\n";
		}
		
		// 任务完成后通知 GatewayService 调度下一条消息
		if (ctx->service) {
			ctx->service->onMessageProcessed(ctx->fd);
		}
	}
}

void GatewayService::onTcpMessage(const TcpConnectionPtr& conn, Buffer& buffer) {
    if (!messageHandler_) {
        std::cerr << "Warning: No message handler set!\n";
        return;
    }

    // 1. 协议拆包（仅负责拆包，在 IO 线程快速完成）
    auto msgs = LengthHeaderCodec::decode(buffer);
    int fd = conn->fd();

    bool needSchedule = false;
    size_t dropped = 0;
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        auto& connQueue = connQueues_[fd];
        
        for (auto& msgStr : msgs) {
            std::cout << "Recv from " << fd << ": " << msgStr << std::endl;
            
            // 检查队列是否已满
            if (connQueue.queue.size() >= MAX_CONN_QUEUE_SIZE) {
                // 策略：丢弃最旧的消息以腾出空间（FIFO 丢弃）
                connQueue.queue.pop_front();
                dropped++;
                std::cerr << "[WARN] Connection " << fd 
                          << " queue full (limit=" << MAX_CONN_QUEUE_SIZE 
                          << "), dropped oldest message\n";
            }
            
            connQueue.queue.push_back({conn, std::move(msgStr)});
        }
        
        // 如果该连接当前没有在运行任务，则需要调度
        if (!connQueue.running && !connQueue.queue.empty()) {
            needSchedule = true;
        }
    }

    // 更新统计信息
    if (dropped > 0) {
        droppedMessages_.fetch_add(dropped, std::memory_order_relaxed);
    }

    // 在释放锁后再调度（scheduleNextMessage 内部会再次加锁并安全弹出）
    if (needSchedule) {
        scheduleNextMessage(fd);
    }
}

void GatewayService::scheduleNextMessage(int fd) {
    // 从队列安全弹出一条消息（锁内完成），然后在锁外提交/执行
    MessageContext msgCtx;
    bool hasMessage = false;
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        auto it = connQueues_.find(fd);
        if (it == connQueues_.end()) return;
        auto& connQueue = it->second;
        if (connQueue.queue.empty()) {
            connQueue.running = false;
            return;
        }
        // 弹出并标记为正在运行
        msgCtx = std::move(connQueue.queue.front());
        connQueue.queue.pop_front();
        connQueue.running = true;
        hasMessage = true;
    }

    if (!hasMessage) return;

    // 此处已释放锁，可以安全地提交任务或同步执行 handler
    if (!threadPool_) {
        try {
            messageHandler_->handleMessage(msgCtx.conn, msgCtx.message);
        }
        catch (const std::exception& e) {
            std::cerr << "Exception in handleMessage: " << e.what() << std::endl;
        }
        catch (...) {
            std::cerr << "Unknown exception in handleMessage\n";
        }
        // 同步执行完毕后继续调度下一条
        onMessageProcessed(fd);
        return;
    }

    // 构建任务上下文并提交到线程池（提交失败需恢复 running 状态）
    auto* taskCtx = new MessageTaskContext{
        messageHandler_,
        msgCtx.conn,
        std::move(msgCtx.message),
        this,
        fd
    };

    try {
        threadPool_->addTask(Task(executeMessageTask, taskCtx));
    }
    catch (...) {
        delete taskCtx;
        // 恢复 running=false，需要在锁内修改
        std::lock_guard<std::mutex> lock(queueMutex_);
        auto it = connQueues_.find(fd);
        if (it != connQueues_.end()) it->second.running = false;
        throw;
    }
}

void GatewayService::onMessageProcessed(int fd) {
    // ✅ 修复：不在锁内调用 scheduleNextMessage
    scheduleNextMessage(fd);
}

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

size_t GatewayService::getActiveQueueCount() const {
    std::lock_guard<std::mutex> lock(queueMutex_);
    return connQueues_.size();
}
