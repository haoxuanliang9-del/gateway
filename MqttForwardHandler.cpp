#include "MqttForwardHandler.h"
#include "TopicRouter.h"
#include "cJSON.h"
#include "MemoryPoolManager.h"
#include "RateLimiter.h"
#include <iostream>
#include <cstdint>
#include <cstring>
#include <arpa/inet.h>

static void* cjson_malloc(size_t size) {
    return MemoryPoolManager::getInstance().allocateCJson(size);
}

static void cjson_free(void* ptr) {
    MemoryPoolManager::getInstance().deallocateCJson(ptr);
}

static KeyedRateLimiter g_deviceRateLimiter(100.0, 100.0);

MqttForwardHandler::MqttForwardHandler(MqttClient* mqtt)
    : mqtt_(mqtt)
{
    static cJSON_Hooks hooks = { cjson_malloc, cjson_free };
    cJSON_InitHooks(&hooks);
}

MqttForwardHandler::~MqttForwardHandler() = default;

void MqttForwardHandler::handleMessage(const TcpConnectionPtr& conn, const std::string& message) {
    processAndForward(conn, message);
}

void MqttForwardHandler::processAndForward(const TcpConnectionPtr& conn, const std::string& rawJson) {
    cJSON* json = cJSON_Parse(rawJson.c_str());
    if (!json) {
        sendErrorResponse(conn, 4001, "invalid json", -1);
        return;
    }

    ValidationResult result = ProtocolValidator::validate(json);
    if (!result.ok) {
        sendErrorResponse(conn, result.code, result.message, result.meta.seq);
        cJSON_Delete(json);
        return;
    }

    if (!g_deviceRateLimiter.allow(result.meta.deviceId)) {
        sendErrorResponse(conn, 4004, "device rate limited", result.meta.seq);
        cJSON_Delete(json);
        return;
    }

    TopicRoute route = TopicRouter::route(result.meta);

    cJSON_AddNumberToObject(json, "gw_id", 888);

    char* newPayload = cJSON_PrintUnformatted(json);
    if (!newPayload) {
        sendErrorResponse(conn, 5001, "json serialize failed", result.meta.seq);
        cJSON_Delete(json);
        return;
    }

    if (mqtt_) {
        mqtt_->publish(route.topic, newPayload, route.qos);
        std::cout << "Forwarded to MQTT topic=" << route.topic
            << " qos=" << route.qos << std::endl;
    }
    else {
        sendErrorResponse(conn, 5001, "mqtt unavailable", result.meta.seq);
    }

    cJSON_free(newPayload);
    cJSON_Delete(json);
}

void MqttForwardHandler::sendErrorResponse(const TcpConnectionPtr& conn, int code, const std::string& msg, int seq) {
    if (!conn || !conn->connected()) {
        return;
    }

    cJSON* resp = cJSON_CreateObject();
    if (!resp) {
        return;
    }

    cJSON_AddNumberToObject(resp, "code", code);
    cJSON_AddStringToObject(resp, "msg", msg.c_str());
    if (seq >= 0) {
        cJSON_AddNumberToObject(resp, "seq", seq);
    }

    char* body = cJSON_PrintUnformatted(resp);
    cJSON_Delete(resp);
    if (!body) {
        return;
    }

    std::string packet = encodeLengthHeader(body);
    cJSON_free(body);
    if (!packet.empty()) {
        conn->send(packet);
    }
}

std::string MqttForwardHandler::encodeLengthHeader(const std::string& payload) const {
    if (payload.size() > UINT16_MAX) {
        return {};
    }

    uint16_t len = htons(static_cast<uint16_t>(payload.size()));
    std::string packet(sizeof(len), '\0');
    std::memcpy(&packet[0], &len, sizeof(len));
    packet.append(payload);
    return packet;
}