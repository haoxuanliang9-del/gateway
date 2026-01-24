#pragma once
#include <functional>
#include <map>
#include "EventLoop.h"
#include "Acceptor.h"
#include "TcpConnection.h"
#include "EventLoopThreadPool.h"
#include "callback.h"


using MessageCallback = std::function<void(const std::shared_ptr<TcpConnection>&, Buffer&)>;

class TcpServer : public NonCopyable {
public:

    TcpServer(EventLoop* loop, int port);
    ~TcpServer() = default;

    void setThreadNum(int numThreads); // 设置子Reactor线程数
    void start();//启动监听


	//为TcpConnection对象设置回调函数，由main调用这些接口设置回调函数
    void setMessageCallback(const MessageCallback& cb) { messageCallback_ = cb; }
    void setConnectionCallback(const ConnectionCallback& cb) { connectionCallback_ = cb; }

private:
	void newConnection(int sockfd);//有新连接到达时的回调函数,作为Acceptor对象的回调函数被调用
    void removeConnection(const TcpConnectionPtr& conn);
    void removeConnectionInLoop(const TcpConnectionPtr& conn);

    EventLoop* loop_; // 主Reactor
    std::unique_ptr<Acceptor> acceptor_;
    std::unique_ptr<EventLoopThreadPool> threadPool_; // 子Reactor线程池
    std::map<int, TcpConnectionPtr> connections_;
    MessageCallback messageCallback_;
    ConnectionCallback connectionCallback_;
    bool started_;//标识服务器是否启动，启动前检查以防止重复启动
};