#pragma once
#include <functional>
#include "EventLoop.h"
#include "SocketUtils.h"

class Acceptor : public NonCopyable {
public:
    Acceptor(EventLoop* loop, int port);
    ~Acceptor() = default;

	void listen();//启动监听
	void setNewConnectionCallback(std::function<void(int)> cb) { newConnectionCallback_ = cb; }//TcpServer构造时调用此函为acceptor设置新连接到达的回调函数

private:
    void handleRead();

    EventLoop* loop_;
    int listenFd_;
    std::unique_ptr<Channel> acceptChannel_;
    std::function<void(int)> newConnectionCallback_;
};