#pragma once
#include <string>
#include <memory>
#include "TcpConnection.h"

// 消息处理器接口
class IMessageHandler {
public:
    virtual ~IMessageHandler() = default;
    
    // 处理解码后的消息
    virtual void handleMessage(const TcpConnectionPtr& conn, const std::string& message) = 0;
};

using MessageHandlerPtr = std::shared_ptr<IMessageHandler>;