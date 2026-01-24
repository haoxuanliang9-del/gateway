#pragma once
#include <memory>
#include <functional>
#include "EventLoop.h"
#include "Channel.h"
#include "SocketUtils.h"
#include "callback.h"
#include "MemoryPoolManager.h"
#include "Buffer.h"

class TcpConnection : public std::enable_shared_from_this<TcpConnection>, public NonCopyable {
public:

    TcpConnection(EventLoop* loop, int sockfd);
    ~TcpConnection();

    int fd() const { return socketFd_; }
    bool connected() const { return state_ == kConnected; }
    EventLoop* getLoop() const { return loop_; } // 获取所属EventLoop

    void connectEstablished();
    void connectDestroyed();
    void send(const std::string& message);

	//回调函数设置接口，由TcpServer对象调用这些接口
    void setMessageCallback(const MessageCallback& cb) { messageCallback_ = cb; }
    void setConnectionCallback(const ConnectionCallback& cb) { connectionCallback_ = cb; }
    void setCloseCallback(const CloseCallback& cb) { closeCallback_ = cb; }


    void* operator new(size_t size) {
        return MemoryPoolManager::getInstance().allocateObject(size);
	}

    void operator delete(void* ptr) {
        MemoryPoolManager::getInstance().deallocateObject(ptr);
	}

private:
    enum StateE { kDisconnected, kConnecting, kConnected };
    Buffer inputBuffer_;   // 读缓冲区
    Buffer outputBuffer_;  // 写缓冲区

    void handleRead();
    void handleWrite();
    void handleClose();
    void handleError();

    EventLoop* loop_;
    int socketFd_;
    std::unique_ptr<Channel> channel_;
    StateE state_;
    

	MessageCallback messageCallback_;//消息到达时的回调函数
	ConnectionCallback connectionCallback_;//连接建立和关闭时的回调函数
	CloseCallback closeCallback_;//连接关闭时的回调函数


};