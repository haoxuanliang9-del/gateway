#include "EventLoopThread.h"
#include <cassert>

EventLoopThread::EventLoopThread()
    : loop_(nullptr)
{
}

EventLoopThread::~EventLoopThread()
{
    if (loop_ != nullptr)
    {
        loop_->quit();
		thread_.join();//阻塞当前线程，等待子线程退出并回收其资源
    }
}


/*
* EventLoopThread对象负责创建一个独立的线程，并在该线程中运行一个EventLoop对象，
* 但EventLoop对象不应该由EventLoopThread初始化，而是由子线程初始化。
* 原因有三点：
* 1.线程亲和性：EventLoop对象在构造时记录了其所属的线程ID（threadId_），用于检查它所有的方法是否都在子线程中运行，所以EventLoop对象必须在子线程中初始化。
* 2.资源管理：EventLoop对象管理着与事件循环相关的资源（如epoll实例、定时器等），这些资源应该由运行它们的线程来创建和销毁，以确保正确的生命周期管理。
* 3.避免竞态：如果EventLoop对象创建在主线程中，而子线程负责执行其方法，则会导致主线程和子线程之间的竞态条件。
* 解决方案：
* EventLoopThread创建一个子线程，在子线程函数中初始化一个子线程的EventLoop对象，并把这个对象的指针传递回主线程。
* 但主线程需要保证子线程完成EventLoop对象的初始化后，才能获取该对象的指针并继续执行。
*/
EventLoop* EventLoopThread::startLoop()
{
    assert(!thread_.joinable());
    
    thread_ = std::thread(&EventLoopThread::threadFunc, this);

    EventLoop* loop = nullptr;
    {
		std::unique_lock<std::mutex> lock(mutex_);//互斥访问loop_
        
		while (loop_ == nullptr)//为防止虚假唤醒(不是由notify_one()唤醒，而是系统随机唤醒的)，必须使用while循环检查条件，以确保是由notify_one()唤醒
        {
			cond_.wait(lock);//等待子线程初始化完成，被唤醒后会尝试获取互斥锁
        }
        loop = loop_;
    }

    return loop;
}

void EventLoopThread::threadFunc()
{
    EventLoop loop; // 创建一个独立的EventLoop对象


    {
        std::unique_lock<std::mutex> lock(mutex_);
        loop_ = &loop;
        cond_.notify_one();
	}//互斥锁在此处释放

    loop.loop(); // 启动事件循环
    
    std::unique_lock<std::mutex> lock(mutex_);
    loop_ = nullptr;
}
