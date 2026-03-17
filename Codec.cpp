#include "Codec.h"
#include <cstring>
#include <iostream>
#include <cstdint>
#include <netinet/in.h>

std::vector<std::string> LengthHeaderCodec::decode(Buffer& buffer) {
    std::vector<std::string> msgs;
    
    while (buffer.readableBytes() >= 2) {
        // 优化：使用 Buffer 的 peekInt16 方法，减少 memcpy 调用
        uint16_t len = ntohs(buffer.peekInt16());

        if (len > 10240 || len == 0) { // 保护
            std::cerr << "Invalid package len " << len << ", clear buffer.\n";
            buffer.retrieveAll();
            break;
        }

        if (buffer.readableBytes() < static_cast<size_t>(2 + len)) break; // 数据不够

        // 优化：直接构造 string，使用移动语义 push_back
        msgs.emplace_back(buffer.peek() + 2, len);
        
        // 标记已读
        buffer.retrieve(2 + len);
    }
    return msgs;
}