#pragma once
#include <vector>
#include <string>
#include "Buffer.h"

class LengthHeaderCodec {
public:
    // 返回解析后的消息，使用 vector 的移动语义减少拷贝
    static std::vector<std::string> decode(Buffer& buffer);
};