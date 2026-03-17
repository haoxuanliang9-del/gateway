#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include "MemoryPoolManager.h"
#include <string>

class Buffer {
public:
    static constexpr size_t kCheapPrepend = 8;      // 预留头部空间
    static constexpr size_t kInitialSize = 1024;    // 初始缓冲区大小
    static constexpr size_t kMaxSize = 100 * 1024 * 1024; // 防止无限增长

    explicit Buffer(size_t initialSize = kInitialSize);
    ~Buffer();

    // 禁用拷贝构造和赋值
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    // 支持移动语义
    Buffer(Buffer&& rhs) noexcept;
    Buffer& operator=(Buffer&& rhs) noexcept;

    // === 基本接口 ===
    size_t readableBytes() const { return writeIndex_ - readIndex_; }
    size_t writableBytes() const { return capacity_ - writeIndex_; }
    size_t prependableBytes() const { return readIndex_; }

    // 获取读指针
    const char* peek() const { return begin() + readIndex_; }
    char* beginWrite() { return begin() + writeIndex_; }
    const char* beginWrite() const { return begin() + writeIndex_; }

    // 优化方法：直接读取网络字节序整数
    uint16_t peekInt16() const {
        uint16_t val;
        memcpy(&val, peek(), sizeof(val));
        return val;
    }

    uint32_t peekInt32() const {
        uint32_t val;
        memcpy(&val, peek(), sizeof(val));
        return val;
    }

    // 标记已读/已写
    void retrieve(size_t len) {
        if (len < readableBytes()) {
            readIndex_ += len;
        } else {
            retrieveAll();
        }
    }

    void retrieveAll() { readIndex_ = writeIndex_ = kCheapPrepend; }

    void retrieveUntil(const char* end) {
        retrieve(end - peek());
    }

    // 获取全部可读数据
    std::string retrieveAllAsString() {
        return retrieveAsString(readableBytes());
    }

    std::string retrieveAsString(size_t len) {
        std::string result(peek(), len);
        retrieve(len);
        return result;
    }

    // === 写入接口 ===
    void append(const char* data, size_t len);
    void append(const std::string& str) { append(str.data(), str.size()); }

    void hasWritten(size_t len) {
        writeIndex_ += len;
    }

    // === 扩容接口 ===
    void ensureWritableBytes(size_t len) {
        if (writableBytes() < len) {
            makeSpace(len);
        }
    }

    // === 调试接口 ===
    size_t capacity() const { return capacity_; }

private:
    // 内部工具函数
    char* begin() { return data_; }
    const char* begin() const { return data_; }

    void makeSpace(size_t len);
    void doExpand(size_t newCapacity);

    char* data_;           // 指向缓冲区的指针
    size_t capacity_;      // 缓冲区容量
    size_t readIndex_;     // 读索引（相对于 data_）
    size_t writeIndex_;    // 写索引（相对于 data_）
};

