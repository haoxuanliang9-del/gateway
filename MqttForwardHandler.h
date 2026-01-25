#pragma once
#include "MessageHandler.h"
#include "MqttClient.h"
#include <string>

// 前向声明
class GatewayService;

// MQTT转发处理器
class MqttForwardHandler : public IMessageHandler {
public:
    explicit MqttForwardHandler(MqttClient* mqtt);
    ~MqttForwardHandler() override;

    void handleMessage(const TcpConnectionPtr& conn, const std::string& message) override;

    // 可选：设置转发主题
    void setTopic(const std::string& topic) { topic_ = topic; }

    // 设置 GatewayService 指针用于任务完成通知
    void setGatewayService(GatewayService* service) { service_ = service; }

private:
    void processAndForward(const std::string& rawJson);

    MqttClient* mqtt_;
    GatewayService* service_ { nullptr };
    std::string topic_{"sensor/data"};
};