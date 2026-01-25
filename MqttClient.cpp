#include "MqttClient.h"
#include <cstring>
#include <iostream>
#include <unistd.h>
#include <sys/socket.h>

MqttClient::MqttClient(EventLoop* loop, const char* id) : loop_(loop) {
    mosq_ = mosquitto_new(id, true, this);
}

MqttClient::~MqttClient() {
    if (mosq_) mosquitto_destroy(mosq_);
}

void MqttClient::connect(const char* host, int port) {
    if (mosquitto_connect(mosq_, host, port, 60) != MOSQ_ERR_SUCCESS) {
        std::cerr << "MQTT Connect failed\n";
        return;
    }
    int fd = mosquitto_socket(mosq_);
    channel_.reset(new Channel(loop_, fd));
    channel_->setReadCallback(std::bind(&MqttClient::handleRead, this));
    channel_->setWriteCallback(std::bind(&MqttClient::handleWrite, this));
    channel_->enableReading();
    loop_->runEvery(0.1, std::bind(&MqttClient::handleTick, this));
}

void MqttClient::publish(const std::string& topic, const std::string& payload) {
    if (loop_->isInLoopThread()) {
        // 在 MQTT 所属的 EventLoop 线程中，直接执行
        mosquitto_publish(mosq_, nullptr, topic.c_str(), payload.size(), payload.c_str(), 0, false);
        if (mosquitto_want_write(mosq_)) {
            channel_->enableWriting();
        }
    } else {
        // 从其他线程调用时，转发到 MQTT 的 EventLoop
        auto t = topic;
        auto p = payload;
        loop_->runInLoop([this, t = std::move(t), p = std::move(p)]() mutable {
            mosquitto_publish(mosq_, nullptr, t.c_str(), p.size(), p.c_str(), 0, false);
            if (mosquitto_want_write(mosq_)) {
                channel_->enableWriting();
            }
        });
    }
}

void MqttClient::handleRead() {
    mosquitto_loop_read(mosq_, 1);
    if (mosquitto_want_write(mosq_)) channel_->enableWriting();
}

void MqttClient::handleWrite() {
    mosquitto_loop_write(mosq_, 1);
    if (!mosquitto_want_write(mosq_)) channel_->disableWriting();
}

void MqttClient::handleTick() {
    mosquitto_loop_misc(mosq_);
    if (mosquitto_want_write(mosq_)) channel_->enableWriting();
}