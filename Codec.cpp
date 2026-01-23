#include "Codec.h"
#include <cstring>
#include <iostream>
#include <cstdint>
#include <netinet/in.h>

std::vector<std::string> LengthHeaderCodec::decode(Buffer& buffer) {
    std::vector<std::string> msgs;
    
    while (buffer.readableBytes() >= 2) {
        uint16_t len;
        memcpy(&len, buffer.peek(), 2);
        len = ntohs(len); // 网络序转主机序

        if (len > 10240 || len == 0) { // 保护
            std::cerr << "Invalid package len " << len << ", clear buffer.\n";
            buffer.retrieveAll();
            break;
        }

        if (buffer.readableBytes() < 2 + len) break; // 数据不够

        // 提取消息内容（跳过 2 字节长度头）
        msgs.push_back(std::string(buffer.peek() + 2, len));
        
        // 标记已读
        buffer.retrieve(2 + len);
    }
    return msgs;
}