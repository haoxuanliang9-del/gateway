#pragma once
#include <memory>
#include <string>
#include "TcpConnection.h"
#include "MqttClient.h"
#include "callback.h"
#include "Buffer.h"

class GatewayService {
public:
    explicit GatewayService(MqttClient* mqtt);

    void onTcpMessage(const TcpConnectionPtr& conn, Buffer& buffer);

private:
    void processAndForward(const std::string& rawJson);  // ¸ÄÎª std::string

    MqttClient* mqtt_;
};