#pragma once
#include <string>
#include <cstdint>
#include "cJSON.h"

struct ProtocolMeta {
    int ver = 0;
    std::string msgType;
    std::string tenantId;
    std::string deviceId;
    int64_t ts = 0;
    int seq = -1;
};

struct ValidationResult {
    bool ok = false;
    int code = 4001;
    std::string message;
    ProtocolMeta meta;
};

class ProtocolValidator {
public:
    static ValidationResult validate(const cJSON* root) {
        ValidationResult result;

        if (!root || !cJSON_IsObject(root)) {
            return makeError(4001, "invalid json object");
        }

        if (!getIntField(root, "ver", result.meta.ver)) {
            return makeError(4001, "invalid field: ver");
        }
        if (result.meta.ver != 1) {
            return makeError(4002, "unsupported protocol version");
        }

        if (!getStringField(root, "msgType", result.meta.msgType)) {
            return makeError(4001, "invalid field: msgType");
        }

        if (!getStringField(root, "tenantId", result.meta.tenantId)) {
            return makeError(4001, "invalid field: tenantId");
        }

        if (!getStringField(root, "deviceId", result.meta.deviceId)) {
            return makeError(4001, "invalid field: deviceId");
        }

        if (!getInt64Field(root, "ts", result.meta.ts) || result.meta.ts <= 0) {
            return makeError(4001, "invalid field: ts");
        }

        if (!getIntField(root, "seq", result.meta.seq)) {
            return makeError(4001, "invalid field: seq");
        }

        result.ok = true;
        result.code = 0;
        return result;
    }

private:
    static ValidationResult makeError(int code, const char* msg) {
        ValidationResult result;
        result.code = code;
        result.message = msg;
        return result;
    }

    static bool getStringField(const cJSON* root, const char* key, std::string& out) {
        const cJSON* node = cJSON_GetObjectItemCaseSensitive(root, key);
        if (!cJSON_IsString(node) || node->valuestring == nullptr || node->valuestring[0] == '\0') {
            return false;
        }
        out = node->valuestring;
        return true;
    }

    static bool getIntField(const cJSON* root, const char* key, int& out) {
        const cJSON* node = cJSON_GetObjectItemCaseSensitive(root, key);
        if (!cJSON_IsNumber(node)) {
            return false;
        }
        out = node->valueint;
        return true;
    }

    static bool getInt64Field(const cJSON* root, const char* key, int64_t& out) {
        const cJSON* node = cJSON_GetObjectItemCaseSensitive(root, key);
        if (!cJSON_IsNumber(node)) {
            return false;
        }
        out = static_cast<int64_t>(node->valuedouble);
        return true;
    }
};
