#include "TcpServer.h"
#include <iostream>
#include "callback.h"

TcpServer::TcpServer(EventLoop* loop, int port)
    : loop_(loop), acceptor_(new Acceptor(loop, port))
{
    acceptor_->setNewConnectionCallback(std::bind(&TcpServer::newConnection, this, std::placeholders::_1));
}

void TcpServer::start() {
    acceptor_->listen();
}

void TcpServer::newConnection(int sockfd) {
    TcpConnectionPtr conn(new TcpConnection(loop_, sockfd));
    connections_[sockfd] = conn;

    conn->setMessageCallback(messageCallback_);
    conn->setConnectionCallback(connectionCallback_);
    conn->setCloseCallback(std::bind(&TcpServer::removeConnection, this, std::placeholders::_1));

    conn->connectEstablished();

}

void TcpServer::removeConnection(const TcpConnectionPtr& conn) {
    connections_.erase(conn->fd());
    conn->connectDestroyed();
}