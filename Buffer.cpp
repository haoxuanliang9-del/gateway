#include "Buffer.h"
#include <cassert>
#include <stdexcept>

Buffer::Buffer(size_t initialSize)
    : capacity_(initialSize + kCheapPrepend),
      readIndex_(kCheapPrepend),
      writeIndex_(kCheapPrepend) {
    // 从内存池分配
    data_ = static_cast<char*>(
        MemoryPoolManager::getInstance().allocateBuffer(capacity_));
    if (!data_) throw std::bad_alloc();
}

Buffer::~Buffer() {
    if (data_) {
        MemoryPoolManager::getInstance().deallocateBuffer(data_);
        data_ = nullptr;
    }
}

Buffer::Buffer(Buffer&& rhs) noexcept
    : data_(rhs.data_), capacity_(rhs.capacity_),
      readIndex_(rhs.readIndex_), writeIndex_(rhs.writeIndex_) {
    rhs.data_ = nullptr;
    rhs.capacity_ = 0;
    rhs.readIndex_ = 0;
    rhs.writeIndex_ = 0;
}

Buffer& Buffer::operator=(Buffer&& rhs) noexcept {
    if (this != &rhs) {
        if (data_) {
            MemoryPoolManager::getInstance().deallocateBuffer(data_);
        }
        data_ = rhs.data_;
        capacity_ = rhs.capacity_;
        readIndex_ = rhs.readIndex_;
        writeIndex_ = rhs.writeIndex_;

        rhs.data_ = nullptr;
        rhs.capacity_ = 0;
        rhs.readIndex_ = 0;
        rhs.writeIndex_ = 0;
    }
    return *this;
}

void Buffer::append(const char* data, size_t len) {
    ensureWritableBytes(len);
    std::memcpy(beginWrite(), data, len);
    hasWritten(len);
}

void Buffer::makeSpace(size_t len) {
    // 策略1：如果头部有足够空间，直接压缩
    if (prependableBytes() + writableBytes() >= len + kCheapPrepend) {
        size_t readable = readableBytes();
        std::memmove(begin() + kCheapPrepend, peek(), readable);
        readIndex_ = kCheapPrepend;
        writeIndex_ = readIndex_ + readable;
        assert(readable == readableBytes());
    }
    // 策略2：需要扩容
    else {
        size_t newCapacity = std::max(
            writeIndex_ + len,
            capacity_ * 2
        );

        if (newCapacity > kMaxSize) {
            throw std::runtime_error("Buffer exceeds max size");
        }

        doExpand(newCapacity);
    }
}

void Buffer::doExpand(size_t newCapacity) {
    // 分配新缓冲区
    char* newData = static_cast<char*>(
        MemoryPoolManager::getInstance().allocateBuffer(newCapacity));
    if (!newData) throw std::bad_alloc();

    // 拷贝现有数据
    size_t readable = readableBytes();
    std::memcpy(newData + kCheapPrepend, peek(), readable);

    // 释放旧缓冲区
    MemoryPoolManager::getInstance().deallocateBuffer(data_);

    // 更新指针
    data_ = newData;
    capacity_ = newCapacity;
    readIndex_ = kCheapPrepend;
    writeIndex_ = readIndex_ + readable;
}
