#pragma once
#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <sys/eventfd.h>
#include <functional>
#include <vector>
#include <memory>
#include <mutex>
#include <thread>
#include "Channel.h"
#include "NonCopyable.h"
#include "timewheel.h"
#include <unordered_map>

class EventLoop : public NonCopyable {
public:
    EventLoop();
    ~EventLoop();

    void loop();//核心事件循环，分发事件到各channel
    void quit();

	void updateChannel(Channel* channel);//更新channel对应的事件到epoll中，持有的对象通过setdisableXXX方法修改感兴趣事件->调用uptade()->调用此方法最终完成更新
    void removeChannel(Channel* channel);

	void runEvery(double interval, std::function<void()> cb);//mqttClient在建立连接后调用此方法注册定时器，并把发送心跳包的函数作为回调函数传入timerCallback_。心跳/维护北向会话

    void addTimer(int fd, uint64_t timeout, std::function<void()> timeoutCallback);
	void removeTimer(int fd);

    // 在当前EventLoop中执行回调
    void runInLoop(std::function<void()> cb);
    // 放入队列，唤醒EventLoop执行回调
    void queueInLoop(std::function<void()> cb);

    // 唤醒EventLoop（用于跨线程调用）
    void wakeup();

    // 判断是否在EventLoop所属线程
    bool isInLoopThread() const { return threadId_ == std::this_thread::get_id(); }

private:
	void handleTimerRead();//定时器事件处理函数，构造loop时初始化定时器并把此函数作为定时器的读事件处理的回调函数，这个函数中会执行timerCallback_
    void handleWakeup(); // 处理wakeup事件
    void doPendingFunctors(); // 执行待处理的回调函数

	using ChannelList = std::vector<Channel*>;
    using Functor = std::function<void()>;

    int epollFd_;//epoll描述符
	int timerFd_;//定时器描述符
    int wakeupFd_; // 用于唤醒EventLoop的eventfd
	std::unique_ptr<Channel> timerChannel_;//定时器对应的channel对象
    std::unique_ptr<Channel> wakeupChannel_; // wakeup对应的channel

    bool quit_;
    bool callingPendingFunctors_; // 标识是否正在执行回调
    const std::thread::id threadId_; // EventLoop所属线程ID
    ChannelList activeChannels_;//活跃的channel列表，epoll返回的发生事件的channel
    const int kMaxEvents = 10000;
    std::vector<struct epoll_event> events_;

    std::function<void()> timerCallback_;//定时器上注册的回调函数

	Wheel wheel_;

	std::unordered_map<int, TimeWheelNode*> timerNodes_;

    std::mutex mutex_;
    std::vector<Functor> pendingFunctors_; // 待执行的回调函数列表
};