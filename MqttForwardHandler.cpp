#include "MqttForwardHandler.h"
#include "GatewayService.h"
#include "cJSON.h"
#include "MemoryPoolManager.h"
#include <iostream>

static void* cjson_malloc(size_t size) {
    return MemoryPoolManager::getInstance().allocateCJson(size);
}

static void cjson_free(void* ptr) {
    MemoryPoolManager::getInstance().deallocateCJson(ptr);
}

MqttForwardHandler::MqttForwardHandler(MqttClient* mqtt)
    : mqtt_(mqtt)
{
    static cJSON_Hooks hooks = {cjson_malloc, cjson_free};
    cJSON_InitHooks(&hooks);
}

MqttForwardHandler::~MqttForwardHandler() = default;

void MqttForwardHandler::handleMessage(const TcpConnectionPtr& conn, const std::string& message) {
    processAndForward(message);
    
    // 任务完成后通知 GatewayService 调度下一条消息
    if (service_) {
        service_->onMessageProcessed(conn->fd());
    }
}

void MqttForwardHandler::processAndForward(const std::string& rawJson) {
    cJSON* json = cJSON_Parse(rawJson.c_str());
    if (!json) {
        std::cerr << "JSON parse error\n";
        return;
    }

    // 业务逻辑：修改 JSON
    cJSON_AddNumberToObject(json, "gw_id", 888);
    char* newPayload = cJSON_PrintUnformatted(json);

    if (mqtt_) {
        mqtt_->publish(topic_.c_str(), newPayload);
        std::cout << "Forwarded to MQTT: " << newPayload << std::endl;
    }

    cJSON_free(newPayload);
    cJSON_Delete(json);
}