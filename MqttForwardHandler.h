#pragma once
#include "MessageHandler.h"
#include "MqttClient.h"
#include <string>

// MQTT转发处理器
class MqttForwardHandler : public IMessageHandler {
public:
    explicit MqttForwardHandler(MqttClient* mqtt);
    ~MqttForwardHandler() override;

    void handleMessage(const TcpConnectionPtr& conn, const std::string& message) override;

    // 可选：设置转发主题
    void setTopic(const std::string& topic) { topic_ = topic; }

private:
    void processAndForward(const std::string& rawJson);

    MqttClient* mqtt_;
    std::string topic_{"sensor/data"};
};