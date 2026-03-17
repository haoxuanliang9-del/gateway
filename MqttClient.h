#pragma once
#include <memory>
#include <string>
#include <functional>
#include <deque>
#include <chrono>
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
    void publish(const std::string& topic, const std::string& payload, int qos = 0);

private:
    struct PendingPublish {
        std::string topic;
        std::string payload;
        int qos = 0;
        int retriesLeft = 3;
    };

    void handleRead();
    void handleWrite();
    void handleTick();

    void tryConnectIfNeeded();
    void markDisconnected();
    void setupChannelIfNeeded();
    void flushPendingPublishes();
    bool publishNow(const std::string& topic, const std::string& payload, int qos);
    void enqueuePending(const std::string& topic, const std::string& payload, int qos, int retriesLeft);

    EventLoop* loop_;
    struct mosquitto* mosq_;
    std::unique_ptr<Channel> channel_;

    std::string host_;
    int port_ = 1883;
    bool connected_ = false;
    bool timerStarted_ = false;
    bool everConnected_ = false;

    std::deque<PendingPublish> pendingPublishes_;
    static constexpr size_t MAX_PENDING_PUBLISH = 10000;

    int reconnectDelayMs_ = 1000;
    std::chrono::steady_clock::time_point nextReconnectAt_{ std::chrono::steady_clock::now() };

    size_t publishSuccess_ = 0;
    size_t publishFail_ = 0;
    size_t reconnectCount_ = 0;
    std::chrono::steady_clock::time_point lastMetricsLogAt_{ std::chrono::steady_clock::now() };
};