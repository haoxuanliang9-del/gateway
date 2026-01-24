#include "TcpServer.h"
#include <iostream>
#include "callback.h"

TcpServer::TcpServer(EventLoop* loop, int port)
    : loop_(loop), 
      acceptor_(new Acceptor(loop, port)),
      threadPool_(new EventLoopThreadPool(loop, 0)),
      started_(false)
{
    acceptor_->setNewConnectionCallback(std::bind(&TcpServer::newConnection, this, std::placeholders::_1));
}

void TcpServer::setThreadNum(int numThreads)
{
    threadPool_.reset(new EventLoopThreadPool(loop_, numThreads));
}

void TcpServer::start() {
    if (!started_)
    {
        started_ = true;
        threadPool_->start(); // 启动子Reactor线程池
    }
    acceptor_->listen();
}

void TcpServer::newConnection(int sockfd) {
    // 从线程池中选择一个EventLoop
    EventLoop* ioLoop = threadPool_->getNextLoop();
    
    TcpConnectionPtr conn(new TcpConnection(ioLoop, sockfd));
    connections_[sockfd] = conn;

    conn->setMessageCallback(messageCallback_);
    conn->setConnectionCallback(connectionCallback_);
    conn->setCloseCallback(std::bind(&TcpServer::removeConnection, this, std::placeholders::_1));

    // 在ioLoop中执行connectEstablished
    ioLoop->runInLoop(std::bind(&TcpConnection::connectEstablished, conn));
}

void TcpServer::removeConnection(const TcpConnectionPtr& conn) {
    // 必须在主EventLoop中删除连接
    loop_->runInLoop(std::bind(&TcpServer::removeConnectionInLoop, this, conn));
}

void TcpServer::removeConnectionInLoop(const TcpConnectionPtr& conn)
{
    connections_.erase(conn->fd());
    // 在conn所属的EventLoop中执行connectDestroyed
    EventLoop* ioLoop = conn->getLoop();
    ioLoop->queueInLoop(std::bind(&TcpConnection::connectDestroyed, conn));
}