#pragma once
#include <string>
#include "ProtocolValidator.h"

struct TopicRoute {
    std::string topic;
    int qos = 0;
};

class TopicRouter {
public:
    static TopicRoute route(const ProtocolMeta& meta) {
        TopicRoute route;

        route.topic = "gw/" +
            sanitizeTopicPart(meta.tenantId) + "/" +
            sanitizeTopicPart(meta.msgType) + "/" +
            sanitizeTopicPart(meta.deviceId);

        if (meta.msgType == "event" || meta.msgType == "alarm") {
            route.qos = 1;
        }
        else {
            route.qos = 0;
        }

        return route;
    }

private:
    static std::string sanitizeTopicPart(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (char c : s) {
            if (c == '/' || c == '+' || c == '#') {
                out.push_back('_');
            }
            else {
                out.push_back(c);
            }
        }
        return out;
    }
};
