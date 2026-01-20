#include "Codec.h"
#include <cstring>
#include <iostream>
#include <bits/stdint-uintn.h>
#include <netinet/in.h>

std::vector<std::string> LengthHeaderCodec::decode(std::string& buffer) {
    std::vector<std::string> msgs;
    while (buffer.size() >= 2) {
        uint16_t len;
        memcpy(&len, buffer.data(), 2);
        len = ntohs(len); // 网络序转主机序

        if (len > 10240 || len == 0) { // 保护
            std::cerr << "Invalid package len " << len << ", clear buffer.\n";
            buffer.clear();
            break;
        }

        if (buffer.size() < 2 + len) break; // 数据不够

        msgs.push_back(buffer.substr(2, len));
        buffer.erase(0, 2 + len);
    }
    return msgs;
}