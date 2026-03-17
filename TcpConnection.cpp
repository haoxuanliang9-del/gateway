#include "TcpConnection.h"
#include <unistd.h>
#include <cstring>
#include <iostream>
#include <sys/socket.h>
#include "callback.h"
#include <assert.h>
#include <string>
#include <stdexcept>  // 同时添加这个，因为代码中使用了 runtime_error
#include <netinet/in.h> // for ntohs

TcpConnection::TcpConnection(EventLoop* loop, int sockfd)
    : loop_(loop),
    socketFd_(sockfd),
    channel_(new Channel(loop, sockfd)),
    state_(kConnecting)
{
    channel_->setReadCallback(std::bind(&TcpConnection::handleRead, this));
    channel_->setWriteCallback(std::bind(&TcpConnection::handleWrite, this));
    channel_->setCloseCallback(std::bind(&TcpConnection::handleClose, this));
    channel_->setErrorCallback(std::bind(&TcpConnection::handleError, this));
}

TcpConnection::~TcpConnection() {
    assert(state_ == kDisconnected);
    ::close(socketFd_);
}

namespace {
constexpr uint64_t kIdleTimeoutMs = 10000; // 10s 空闲超时
}

void TcpConnection::connectEstablished() {
    state_ = kConnected;
    channel_->enableReading();
    loop_->addTimer(socketFd_, kIdleTimeoutMs, std::bind(&TcpConnection::handleClose, this));

    if (connectionCallback_) connectionCallback_(shared_from_this());
}

void TcpConnection::connectDestroyed() {
    if (state_ == kConnected) {
        state_ = kDisconnected;
        channel_->disableAll();
        if (connectionCallback_) connectionCallback_(shared_from_this());
    }
    channel_->remove(); // 从 epoll 移除
}

void TcpConnection::send(const std::string& message) {
    if (state_ == kConnected) {
        if (loop_->isInLoopThread())
        {
            // 在IO线程直接发送
            ssize_t nwrote = ::write(socketFd_, message.data(), message.size());
            if (nwrote < 0) perror("TcpConnection::send");
        }
        else
        {
            // 跨线程调用，放入队列
            // 优化：使用移动捕获避免拷贝
            std::string msg(message);
            loop_->runInLoop([this, msg = std::move(msg)]() {
                ssize_t nwrote = ::write(socketFd_, msg.data(), msg.size());
                if (nwrote < 0) perror("TcpConnection::send");
            });
        }
    }
}

void TcpConnection::handleRead() {
    char buf[65536];
    ssize_t n = ::read(socketFd_, buf, sizeof buf);
    if (n > 0) {

        inputBuffer_.append(buf, n);
        // 收到心跳/数据后重置 10s 空闲超时
        loop_->addTimer(socketFd_, kIdleTimeoutMs, std::bind(&TcpConnection::handleClose, this));
        if (messageCallback_) messageCallback_(shared_from_this(), inputBuffer_);
    }
    else if (n == 0) {
        handleClose();
    }
    else {
        handleError();
    }
}

void TcpConnection::handleWrite() {
    if (channel_->isWriting()) {
        channel_->disableWriting();
    }
}

void TcpConnection::handleClose() {

    state_ = kDisconnected;
    channel_->disableAll();

	loop_->removeTimer(socketFd_);

    TcpConnectionPtr guardThis(shared_from_this());
    if (closeCallback_) closeCallback_(guardThis);
}

void TcpConnection::handleError() {
    int err = 0;
    socklen_t len = sizeof err;
    getsockopt(socketFd_, SOL_SOCKET, SO_ERROR, &err, &len);
    // std::cerr << "TcpConnection error: " << err << std::endl;
}