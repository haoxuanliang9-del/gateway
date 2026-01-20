#pragma once
#include <vector>
#include <string>

class LengthHeaderCodec {
public:
    static std::vector<std::string> decode(std::string& buffer);
};