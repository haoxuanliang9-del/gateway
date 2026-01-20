#pragma once
#include <sys/epoll.h>
#include <functional>
#include "NonCopyable.h"
#include "MemoryPoolManager.h"

class EventLoop; // 前向声明

class Channel : public NonCopyable {
public:
    using EventCallback = std::function<void()>;

    Channel(EventLoop* loop, int fd);
    ~Channel();

	void handleEvent();//根据epoll返回的revents_值调用相应的回调函数处理事件


	//设置各种事件的回调函数，由channel对应的Acceptor、TcpConnection或MqttClient对象设置
    void setReadCallback(EventCallback cb) { readCallback_ = std::move(cb); }
    void setWriteCallback(EventCallback cb) { writeCallback_ = std::move(cb); }
    void setCloseCallback(EventCallback cb) { closeCallback_ = std::move(cb); }
    void setErrorCallback(EventCallback cb) { errorCallback_ = std::move(cb); }

    int fd() const { return fd_; }
    uint32_t events() const { return events_; }
    void setRevents(uint32_t revt) { revents_ = revt; }

    int index() const { return index_; }
    void setIndex(int idx) { index_ = idx; }


	//设置关注的事件，由channel对应的Acceptor、TcpConnection或MqttClient对象设置
    void enableReading() { events_ |= (EPOLLIN | EPOLLPRI); update(); }
    void disableReading() { events_ &= ~(EPOLLIN | EPOLLPRI); update(); }
    void enableWriting() { events_ |= EPOLLOUT; update(); }
    void disableWriting() { events_ &= ~EPOLLOUT; update(); }
    void disableAll() { events_ = 0; update(); }
    void remove();

    bool isWriting() const { return events_ & EPOLLOUT; }



    void* operator new(size_t size) {
		return MemoryPoolManager::getInstance().allocateObject(size);
    }

    void operator delete(void* ptr) {
		MemoryPoolManager::getInstance().deallocateObject(ptr);
	}

private:
    void update();

	EventLoop* loop_;//持有核心事件循环对象的指针
	const int fd_;//每个注册到epoll中的fd都会对应一个channel对象
	uint32_t events_;//通过调用各enableXXX和disableXXX方法设置关注事件，并会自动调用update方法，最终调用EventLoop的updateChannel方法，更新epoll中的事件
	uint32_t revents_;//epoll通过setRevents方法把实际发生的事件传递给channel对象，并调用channel对象的handleEvent方法处理revents_事件
	int index_;//初始为-1标示没有被添加到epoll中，添加到epoll后置为1


	//事件回调，由channel对应的Acceptor、TcpConnection或MqttClient对象设置
    EventCallback readCallback_;//读事件回调
    EventCallback writeCallback_;//写事件回调
    EventCallback errorCallback_;//错误事件回调
	EventCallback closeCallback_;//关闭事件回调
};