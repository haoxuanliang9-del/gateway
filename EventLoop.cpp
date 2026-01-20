#include "EventLoop.h"
#include <unistd.h>
#include <cstring>
#include <cassert>
#include <iostream>
#include <time.h>

EventLoop::EventLoop()
    : epollFd_(epoll_create1(EPOLL_CLOEXEC)),
    timerFd_(timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC)),
    quit_(false),
    events_(kMaxEvents)
{
    if (epollFd_ < 0) {
        perror("epoll_create error");
        exit(1);
    }

    timerChannel_.reset(new Channel(this, timerFd_));
	timerChannel_->setReadCallback(std::bind(&EventLoop::handleTimerRead, this));//把EventLoop中的handleTimerRead方法绑定为回调函数，handleTimerRead中会执行timerCallback_
	timerChannel_->enableReading();//->Eventloop::updateChannel,把timerChannel_添加到epoll中监听

	initWheel(&wheel_);
}

EventLoop::~EventLoop() {
    close(timerFd_);
    close(epollFd_);

	clearTimeWheel(&wheel_);
}

void EventLoop::updateChannel(Channel* channel) {
    struct epoll_event ev;
    bzero(&ev, sizeof ev);
    ev.events = channel->events();
    ev.data.ptr = channel;
    int fd = channel->fd();

    if (channel->index() < 0) { // New -> Add
        epoll_ctl(epollFd_, EPOLL_CTL_ADD, fd, &ev);
        channel->setIndex(1);
    }
    else { // Exists -> Mod
        epoll_ctl(epollFd_, EPOLL_CTL_MOD, fd, &ev);
    }
}

void EventLoop::removeChannel(Channel* channel) {
    int fd = channel->fd();
    if (channel->index() == 1) {
        epoll_ctl(epollFd_, EPOLL_CTL_DEL, fd, nullptr);
        channel->setIndex(-1);
        channel->disableAll();
    }
}

void EventLoop::loop() {
    const int kPollTimeoutMs = 1000; // 定期唤醒，驱动时间轮
    while (!quit_) {
        activeChannels_.clear();
        int numEvents = epoll_wait(epollFd_, events_.data(), kMaxEvents, kPollTimeoutMs);
        if (numEvents < 0 && errno != EINTR) {
            perror("epoll_wait error");
            break;
        }

        for (int i = 0; i < numEvents; ++i) {
            Channel* ch = static_cast<Channel*>(events_[i].data.ptr);
            ch->setRevents(events_[i].events);
            activeChannels_.push_back(ch);
        }

        for (Channel* ch : activeChannels_) {
            ch->handleEvent();//事件处理入口
        }
		expireTimer(&wheel_);//检查时间轮，执行到期定时器的回调函数
    }
}

void EventLoop::quit() { quit_ = true; }

void EventLoop::runEvery(double interval, std::function<void()> cb) {
    timerCallback_ = cb;
    struct itimerspec newValue;
    bzero(&newValue, sizeof newValue);
    newValue.it_value.tv_sec = static_cast<time_t>(interval);
    newValue.it_value.tv_nsec = static_cast<long>((interval - static_cast<time_t>(interval)) * 1e9);
    newValue.it_interval = newValue.it_value;

    timerfd_settime(timerFd_, 0, &newValue, nullptr);
}

void EventLoop::addTimer(int fd, uint64_t timeout, std::function<void()> timeoutCallback)
{
    //取消旧定时器
	auto it = timerNodes_.find(fd);
    if (it != timerNodes_.end())
    {
        cancelTimer(it->second);
		timerNodes_.erase(it);
    }

	//添加新定时器
    TimeWheelNode* node=  addNewTimer(
        &wheel_,
        [](void* args) {
            auto* cb = static_cast<std::function<void()>*>(args);
            if (cb)
            {
                (*cb)();
                delete cb;
            }
        },
        timeout,
		static_cast<void*>(new std::function<void()>(timeoutCallback))
        );
        
    if (node) {
        timerNodes_[fd] = node;
    }
}

void EventLoop::removeTimer(int fd)
{
    auto it = timerNodes_.find(fd);
    if (it != timerNodes_.end())
    {
        cancelTimer(it->second);
        timerNodes_.erase(it);
	}
}



void EventLoop::handleTimerRead() {
    uint64_t howmany;
    ssize_t n = read(timerFd_, &howmany, sizeof howmany);
    if (n != sizeof howmany) return;
    if (timerCallback_) timerCallback_();
}