#pragma once
#include <memory>
#include <string>
#include <functional>
#include "EventLoop.h"
#include "Channel.h"

extern "C" {
#include <mosquitto.h>
}


class MqttClient : public NonCopyable {
public:
    MqttClient(EventLoop* loop, const char* id);
    ~MqttClient();

    void connect(const char* host, int port);
    void publish(const std::string& topic, const std::string& payload);

private:
    void handleRead();
    void handleWrite();
    void handleTick();

    EventLoop* loop_;
    struct mosquitto* mosq_;
    std::unique_ptr<Channel> channel_;
};