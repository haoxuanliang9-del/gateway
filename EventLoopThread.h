#pragma once
#include "EventLoop.h"
#include "NonCopyable.h"
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>

class EventLoopThread : public NonCopyable {
public:

    EventLoopThread();
    ~EventLoopThread();

    EventLoop* startLoop(); // 启动线程，返回该线程内的EventLoop对象

private:
    void threadFunc(); // 线程函数

    EventLoop* loop_;
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable cond_;
};
