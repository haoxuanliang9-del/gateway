#pragma once
#include <functional>
#include <map>
#include "EventLoop.h"
#include "Acceptor.h"
#include "TcpConnection.h"
#include "callback.h"

// 将回调改为接受 Buffer&
using MessageCallback = std::function<void(const std::shared_ptr<TcpConnection>&, Buffer&)>;

class TcpServer : public NonCopyable {
public:


    TcpServer(EventLoop* loop, int port);
    ~TcpServer() = default;

    void start();//启动监听
	//为TcpConnection对象设置回调函数，由main调用这些接口设置回调函数
    void setMessageCallback(const MessageCallback& cb) { messageCallback_ = cb; }
    void setConnectionCallback(const ConnectionCallback& cb) { connectionCallback_ = cb; }

private:
	void newConnection(int sockfd);//有新连接到达时的回调函数,作为Acceptor对象的回调函数被调用
    void removeConnection(const TcpConnectionPtr& conn);

    EventLoop* loop_;
    std::unique_ptr<Acceptor> acceptor_;
    std::map<int, TcpConnectionPtr> connections_;
    MessageCallback messageCallback_;
    ConnectionCallback connectionCallback_;
};