#pragma once
#include "MessageHandler.h"
#include "MqttClient.h"
#include "ProtocolValidator.h"
#include <string>

// MQTT转发处理器
class MqttForwardHandler : public IMessageHandler {
public:
    explicit MqttForwardHandler(MqttClient* mqtt);
    ~MqttForwardHandler() override;

    void handleMessage(const TcpConnectionPtr& conn, const std::string& message) override;

private:
    void processAndForward(const TcpConnectionPtr& conn, const std::string& rawJson);
    void sendErrorResponse(const TcpConnectionPtr& conn, int code, const std::string& msg, int seq);
    std::string encodeLengthHeader(const std::string& payload) const;

    MqttClient* mqtt_;
};