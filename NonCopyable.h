#pragma once
#include <functional>
#include <memory>

class NonCopyable {
protected:
    NonCopyable() = default;
	~NonCopyable() = default;
public:
    NonCopyable(const NonCopyable&) = delete;
    NonCopyable& operator=(const NonCopyable&) = delete;
};