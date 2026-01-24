#pragma once
#include <memory>
#include <string>
#include <vector>
#include "TcpConnection.h"
#include "callback.h"
#include "Buffer.h"
#include "MessageHandler.h"
#include "threadpool.h"

class GatewayService {
public:
    GatewayService() = default;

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

private:
    MessageHandlerPtr messageHandler_;
    ThreadPool* threadPool_ { nullptr };
};