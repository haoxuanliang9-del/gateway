#include "MqttClient.h"
#include <iostream>
#include <algorithm>

MqttClient::MqttClient(EventLoop* loop, const char* id)
    : loop_(loop) {
    mosq_ = mosquitto_new(id, true, this);
}

MqttClient::~MqttClient() {
    if (channel_) {
        channel_->disableAll();
        channel_->remove();
    }
    if (mosq_) {
        mosquitto_destroy(mosq_);
    }
}

void MqttClient::connect(const char* host, int port) {
    host_ = host ? host : "127.0.0.1";
    port_ = port;
    reconnectDelayMs_ = 1000;
    nextReconnectAt_ = std::chrono::steady_clock::now();

    if (!timerStarted_) {
        loop_->runEvery(0.1, std::bind(&MqttClient::handleTick, this));
        timerStarted_ = true;
    }

    tryConnectIfNeeded();
}

void MqttClient::publish(const std::string& topic, const std::string& payload, int qos) {
    if (loop_->isInLoopThread()) {
        if (!publishNow(topic, payload, qos)) {
            enqueuePending(topic, payload, qos, 3);
        }
        return;
    }

    auto t = topic;
    auto p = payload;
    loop_->runInLoop([this, t = std::move(t), p = std::move(p), qos]() mutable {
        if (!publishNow(t, p, qos)) {
            enqueuePending(t, p, qos, 3);
        }
    });
}

void MqttClient::tryConnectIfNeeded() {
    if (connected_ || !mosq_) {
        return;
    }

    int rc = MOSQ_ERR_UNKNOWN;
    if (!everConnected_) {
        rc = mosquitto_connect(mosq_, host_.c_str(), port_, 60);
        if (rc == MOSQ_ERR_SUCCESS) {
            everConnected_ = true;
        }
    }
    else {
        rc = mosquitto_reconnect(mosq_);
    }

    if (rc == MOSQ_ERR_SUCCESS) {
        connected_ = true;
        reconnectDelayMs_ = 1000;
        setupChannelIfNeeded();
        std::cout << "[MQTT] connected to " << host_ << ":" << port_ << std::endl;
    }
    else {
        connected_ = false;
        reconnectCount_++;
        nextReconnectAt_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(reconnectDelayMs_);
        reconnectDelayMs_ = std::min(reconnectDelayMs_ * 2, 30000);
    }
}

void MqttClient::markDisconnected() {
    if (!connected_) {
        return;
    }

    connected_ = false;
    reconnectCount_++;
    nextReconnectAt_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(reconnectDelayMs_);
    reconnectDelayMs_ = std::min(reconnectDelayMs_ * 2, 30000);
}

void MqttClient::setupChannelIfNeeded() {
    int fd = mosquitto_socket(mosq_);
    if (fd < 0) {
        connected_ = false;
        return;
    }

    if (!channel_ || channel_->fd() != fd) {
        if (channel_) {
            channel_->disableAll();
            channel_->remove();
        }
        channel_.reset(new Channel(loop_, fd));
        channel_->setReadCallback(std::bind(&MqttClient::handleRead, this));
        channel_->setWriteCallback(std::bind(&MqttClient::handleWrite, this));
    }

    channel_->enableReading();
}

bool MqttClient::publishNow(const std::string& topic, const std::string& payload, int qos) {
    if (!connected_ || !mosq_) {
        publishFail_++;
        return false;
    }

    int rc = mosquitto_publish(mosq_, nullptr, topic.c_str(), static_cast<int>(payload.size()), payload.c_str(), qos, false);
    if (rc != MOSQ_ERR_SUCCESS) {
        publishFail_++;
        markDisconnected();
        return false;
    }

    publishSuccess_++;
    if (channel_ && mosquitto_want_write(mosq_)) {
        channel_->enableWriting();
    }
    return true;
}

void MqttClient::enqueuePending(const std::string& topic, const std::string& payload, int qos, int retriesLeft) {
    if (pendingPublishes_.size() >= MAX_PENDING_PUBLISH) {
        publishFail_++;
        return;
    }

    PendingPublish item;
    item.topic = topic;
    item.payload = payload;
    item.qos = qos;
    item.retriesLeft = retriesLeft;
    pendingPublishes_.push_back(std::move(item));
}

void MqttClient::flushPendingPublishes() {
    if (!connected_) {
        return;
    }

    const size_t maxBatch = 100;
    size_t count = 0;
    while (!pendingPublishes_.empty() && count < maxBatch) {
        PendingPublish msg = std::move(pendingPublishes_.front());
        pendingPublishes_.pop_front();

        if (!publishNow(msg.topic, msg.payload, msg.qos)) {
            if (msg.retriesLeft > 0) {
                enqueuePending(msg.topic, msg.payload, msg.qos, msg.retriesLeft - 1);
            }
            break;
        }

        ++count;
    }
}

void MqttClient::handleRead() {
    if (!mosq_) {
        return;
    }

    int rc = mosquitto_loop_read(mosq_, 1);
    if (rc != MOSQ_ERR_SUCCESS) {
        markDisconnected();
    }

    if (channel_ && connected_ && mosquitto_want_write(mosq_)) {
        channel_->enableWriting();
    }
}

void MqttClient::handleWrite() {
    if (!mosq_) {
        return;
    }

    int rc = mosquitto_loop_write(mosq_, 1);
    if (rc != MOSQ_ERR_SUCCESS) {
        markDisconnected();
        return;
    }

    if (channel_ && !mosquitto_want_write(mosq_)) {
        channel_->disableWriting();
    }
}

void MqttClient::handleTick() {
    auto now = std::chrono::steady_clock::now();

    if (!connected_ && now >= nextReconnectAt_) {
        tryConnectIfNeeded();
    }

    if (connected_) {
        int rc = mosquitto_loop_misc(mosq_);
        if (rc != MOSQ_ERR_SUCCESS) {
            markDisconnected();
        }
        else {
            flushPendingPublishes();
        }
    }

    if (now - lastMetricsLogAt_ >= std::chrono::seconds(5)) {
        lastMetricsLogAt_ = now;
        std::cout << "[MQTT] connected=" << (connected_ ? 1 : 0)
            << " pending=" << pendingPublishes_.size()
            << " pub_ok=" << publishSuccess_
            << " pub_fail=" << publishFail_
            << " reconnects=" << reconnectCount_
            << std::endl;
    }
}