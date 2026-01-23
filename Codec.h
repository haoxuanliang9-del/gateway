#pragma once
#include <vector>
#include <string>
#include "Buffer.h"

class LengthHeaderCodec {
public:
    static std::vector<std::string> decode(Buffer& buffer);
};