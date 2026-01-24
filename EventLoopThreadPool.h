#pragma once
#include "EventLoop.h"
#include "EventLoopThread.h"
#include "NonCopyable.h"
#include <vector>
#include <memory>
#include <functional>

class EventLoopThreadPool : public NonCopyable {
public:
    using ThreadInitCallback = std::function<void(EventLoop*)>;

    EventLoopThreadPool(EventLoop* baseLoop, int numThreads);
    ~EventLoopThreadPool();

    void start();

    // 用轮询方式分配一个EventLoop
    EventLoop* getNextLoop();

    bool started() const { return started_; }

private:
    EventLoop* baseLoop_; // 主Reactor（Acceptor所在的EventLoop）
    bool started_;
    int numThreads_; // 子Reactor数量
    int next_; // 轮询索引
    std::vector<std::unique_ptr<EventLoopThread>> threads_;
    std::vector<EventLoop*> loops_;
};
