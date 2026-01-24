#include "GatewayService.h"
#include <iostream>
#include <memory>
#include "Codec.h"

namespace {
	struct MessageTaskContext {
		MessageHandlerPtr handler;
		TcpConnectionPtr conn;
		std::string message;
	};

	void executeMessageTask(void* arg) {
		std::unique_ptr<MessageTaskContext> ctx(static_cast<MessageTaskContext*>(arg));
		if (ctx->handler) {
			ctx->handler->handleMessage(ctx->conn, ctx->message);
		}
	}
}

void GatewayService::onTcpMessage(const TcpConnectionPtr& conn, Buffer& buffer) {
    // 1. 协议拆包（仅负责拆包）
    auto msgs = LengthHeaderCodec::decode(buffer);

    // 2. 分发给业务处理器
    if (messageHandler_) {
        for (const auto& msgStr : msgs) {
            std::cout << "Recv from " << conn->fd() << ": " << msgStr << std::endl;
			if (threadPool_) {
				auto* ctx = new MessageTaskContext{ messageHandler_, conn, msgStr };
				threadPool_->addTask(Task(executeMessageTask, ctx));
			}
			else {
				messageHandler_->handleMessage(conn, msgStr);
			}
        }
    }
    else {
        std::cerr << "Warning: No message handler set!\n";
    }
}