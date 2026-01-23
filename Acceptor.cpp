#include "Acceptor.h"
#include <unistd.h>
#include <cstring>
#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include <sys/resource.h>

Acceptor::Acceptor(EventLoop* loop, int port)
    : loop_(loop), listenFd_(socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0))
{
    // 尽量提升进程可用的文件描述符上限，避免高并发 accept 时 EMFILE
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) == 0) {
        const rlim_t target = rl.rlim_max < 200000 ? rl.rlim_max : 200000;
        if (rl.rlim_cur < target) {
            struct rlimit newRl{target, rl.rlim_max};
            if (setrlimit(RLIMIT_NOFILE, &newRl) != 0) {
                perror("setrlimit RLIMIT_NOFILE");
            }
        }
    } else {
        perror("getrlimit RLIMIT_NOFILE");
    }

    int opt = 1;
    setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof opt);

    struct sockaddr_in addr;
    bzero(&addr, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<uint16_t>(port));

    if (::bind(listenFd_, (struct sockaddr*)&addr, sizeof addr) < 0) {
        perror("bind failed");
        exit(1);
    }

    acceptChannel_.reset(new Channel(loop_, listenFd_));
    acceptChannel_->setReadCallback(std::bind(&Acceptor::handleRead, this));
}

void Acceptor::listen() {
    const int kBacklog = 65535;
    if (::listen(listenFd_, kBacklog) < 0) {
        perror("listen failed");
        exit(1);
    }
    acceptChannel_->enableReading();
}

void Acceptor::handleRead() {
    struct sockaddr_in peerAddr;
    socklen_t len = sizeof peerAddr;
    
    int count = 0;
    while (true) {
        int connfd = ::accept4(listenFd_, (struct sockaddr*)&peerAddr, &len, SOCK_NONBLOCK | SOCK_CLOEXEC);
        
        if (connfd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (count > 0) {
                    std::cout << "[Acceptor] Accepted " << count << " connections in this batch\n";
                }
                break;
            } else {
                perror("accept error");
                break;
            }
        }
        
        count++;
        if (newConnectionCallback_) {
            newConnectionCallback_(connfd);
        }
    }
}