#include "GatewayService.h"
#include <iostream>
#include "cJSON.h"
#include "Codec.h"

static void* cjson_malloc(size_t size) {//加static，作用域限制在此文件
    return MemoryPoolManager::getInstance().allocateCJson(size);
}

static void cjson_free(void* ptr) {
    MemoryPoolManager::getInstance().deallocateCJson(ptr);
}

GatewayService::GatewayService(MqttClient* mqtt)
    : mqtt_(mqtt)
{
    static cJSON_Hooks hooks = {
    cjson_malloc,
    cjson_free
    };

    cJSON_InitHooks(&hooks);
}

void GatewayService::onTcpMessage(const TcpConnectionPtr& conn, std::string& buffer) {
    // 1. 协议拆包
    auto msgs = LengthHeaderCodec::decode(buffer);

    // 2. 业务处理
    for (const auto& msgStr : msgs) {
        std::cout << "Recv from " << conn->fd() << ": " << msgStr << std::endl;
        processAndForward(msgStr);
    }


}

void GatewayService::processAndForward(const std::string& rawJson) {
    cJSON* json = cJSON_Parse(rawJson.c_str());
    if (!json) {
        std::cerr << "JSON parse error\n";
        return;
    }

    // 业务逻辑：修改 JSON
    cJSON_AddNumberToObject(json, "gw_id", 888);
    char* newPayload = cJSON_PrintUnformatted(json);

    if (mqtt_) {
        mqtt_->publish("sensor/data", newPayload);
        std::cout << "Forwarded to MQTT: " << newPayload << std::endl;
    }

    cJSON_free(newPayload);
    cJSON_Delete(json);
}