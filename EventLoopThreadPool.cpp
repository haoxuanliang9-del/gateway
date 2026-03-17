#include "EventLoopThreadPool.h"
#include <cassert>

EventLoopThreadPool::EventLoopThreadPool(EventLoop* baseLoop, int numThreads)
    : baseLoop_(baseLoop),
      started_(false),
      numThreads_(numThreads),
      next_(0)
{
}

EventLoopThreadPool::~EventLoopThreadPool()
{
    // 不需要手动删除loop，它们是栈上的对象，会随线程退出自动销毁
}

void EventLoopThreadPool::start()
{
    assert(!started_);
    
    started_ = true;

    for (int i = 0; i < numThreads_; ++i)
    {
        std::unique_ptr<EventLoopThread> t(new EventLoopThread());
        loops_.push_back(t->startLoop());
        threads_.push_back(std::move(t));
    }
}

EventLoop* EventLoopThreadPool::getNextLoop()
{
    assert(started_);
    
    EventLoop* loop = baseLoop_;

    // 如果有子线程，采用轮询方式分配
    if (!loops_.empty())
    {
        loop = loops_[next_];
        next_ = (next_ + 1) % static_cast<int>(loops_.size());
    }

    return loop;
}
