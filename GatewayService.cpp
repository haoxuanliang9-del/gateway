#include "GatewayService.h"
#include <iostream>
#include <memory>
#include <chrono>
#include <string>
#include "Codec.h"

namespace {
	struct MessageTaskContext {
		MessageHandlerPtr handler;
		TcpConnectionPtr conn;
		std::string message;
		std::chrono::steady_clock::time_point enqueueTime;
		GatewayService* service;
		int fd;
	};

	void executeMessageTask(void* arg) {
		std::unique_ptr<MessageTaskContext> ctx(static_cast<MessageTaskContext*>(arg));
		bool success = true;
		try {
			if (ctx->handler) {
				ctx->handler->handleMessage(ctx->conn, ctx->message);
			}
		}
		catch (const std::exception& e) {
			success = false;
			std::cerr << "Exception in executeMessageTask: " << e.what() << std::endl;
		}
		catch (...) {
			success = false;
			std::cerr << "Unknown exception in executeMessageTask\n";
		}
		
		// 任务完成后通知 GatewayService 调度下一条消息
		if (ctx->service) {
			auto now = std::chrono::steady_clock::now();
			double latencyMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - ctx->enqueueTime).count();
			ctx->service->onTaskFinished(ctx->fd, latencyMs, success);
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
    metrics_.onReceived(msgs.size());

    bool needSchedule = false;
    size_t dropped = 0;
    size_t rateLimited = 0;
    size_t accepted = 0;
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        auto& connQueue = connQueues_[fd];
        
        for (auto& msgStr : msgs) {
            if (!connRateLimiter_.allow(std::to_string(fd))) {
                rateLimited++;
                continue;
            }

            if (totalQueuedMessages_ >= MAX_GLOBAL_QUEUE_SIZE) {
                dropped++;
                continue;
            }
            
            // 检查队列是否已满
            if (connQueue.queue.size() >= MAX_CONN_QUEUE_SIZE) {
                // 策略：丢弃最旧的消息以腾出空间（FIFO 丢弃）
                connQueue.queue.pop_front();
                dropped++;
                if (totalQueuedMessages_ > 0) {
                    --totalQueuedMessages_;
                }
                std::cerr << "[WARN] Connection " << fd 
                          << " queue full (limit=" << MAX_CONN_QUEUE_SIZE 
                          << "), dropped oldest message\n";
            }
            
            connQueue.queue.push_back({conn, std::move(msgStr), std::chrono::steady_clock::now()});
            ++totalQueuedMessages_;
            ++accepted;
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
    if (accepted > 0) {
        metrics_.onAccepted(accepted);
    }
    if (dropped > 0) {
        metrics_.onDropped(dropped);
    }
    if (rateLimited > 0) {
        metrics_.onRateLimited(rateLimited);
    }

    auto snapshot = queueSnapshot();
    metrics_.maybeReport(snapshot.first, snapshot.second);

    // 在释放锁后再调度（scheduleNextMessage 内部会再次加锁并安全弹出）
    if (needSchedule) {
        scheduleNextMessage(fd);
    }
}

void GatewayService::scheduleNextMessage(int fd) {
    // 从队列安全弹出一条消息（锁内完成），然后在锁外提交/执行
    MessageContext msgCtx;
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
        if (totalQueuedMessages_ > 0) {
            --totalQueuedMessages_;
        }
        connQueue.running = true;
    }

    // 此处已释放锁，可以安全地提交任务或同步执行 handler
    if (!threadPool_) {
        bool success = true;
        try {
            messageHandler_->handleMessage(msgCtx.conn, msgCtx.message);
        }
        catch (const std::exception& e) {
            success = false;
            std::cerr << "Exception in handleMessage: " << e.what() << std::endl;
        }
        catch (...) {
            success = false;
            std::cerr << "Unknown exception in handleMessage\n";
        }
        auto now = std::chrono::steady_clock::now();
        double latencyMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - msgCtx.enqueueTime).count();
        onTaskFinished(fd, latencyMs, success);
        return;
    }

    // 构建任务上下文并提交到线程池（提交失败需恢复 running 状态）
    auto* taskCtx = new MessageTaskContext{
        messageHandler_,
        msgCtx.conn,
        std::move(msgCtx.message),
        msgCtx.enqueueTime,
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

void GatewayService::onTaskFinished(int fd, double latencyMs, bool success) {
    metrics_.onProcessed();
    metrics_.observeLatencyMs(latencyMs);
    if (!success) {
        metrics_.onProcessError();
    }

    auto snapshot = queueSnapshot();
    metrics_.maybeReport(snapshot.first, snapshot.second);
    onMessageProcessed(fd);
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
        if (totalQueuedMessages_ >= remaining) {
            totalQueuedMessages_ -= remaining;
        }
        else {
            totalQueuedMessages_ = 0;
        }
        connQueues_.erase(it);
    }
}

size_t GatewayService::getActiveQueueCount() const {
    std::lock_guard<std::mutex> lock(queueMutex_);
    return connQueues_.size();
}

std::pair<size_t, size_t> GatewayService::queueSnapshot() const {
    std::lock_guard<std::mutex> lock(queueMutex_);
    return { connQueues_.size(), totalQueuedMessages_ };
}
