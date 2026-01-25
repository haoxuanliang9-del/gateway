#include <iostream>
#include <signal.h>
#include <thread>
#include <iomanip>
#include "EventLoop.h"
#include "TcpServer.h"
#include "MqttClient.h"
#include "GatewayService.h"
#include "MemoryPoolManager.h"
#include "MqttForwardHandler.h"
#include "threadpool.h"

void ignoreSigPipe() {
    signal(SIGPIPE, SIG_IGN);
}

EventLoop* g_loop = nullptr;

// 监控线程：定期输出内存池统计信息
void monitorMemoryPool(double interval) {
    while (true) {
        std::this_thread::sleep_for(
            std::chrono::milliseconds(static_cast<int>(interval * 1000))
        );

        auto& mgr = MemoryPoolManager::getInstance();
        size_t objMalloc = mgr.connMallocCount();
        size_t objFree = mgr.connFreeCount();
        size_t jsonMalloc = mgr.jsonMallocCount();
        size_t jsonFree = mgr.jsonFreeCount();

        std::cout << "\n" << std::string(70, '=') << std::endl;
        std::cout << "?? Memory Pool Statistics" << std::endl;
        std::cout << std::string(70, '=') << std::endl;

        std::cout << std::left << std::setw(30) << "Object Pool:"
            << "Malloc=" << std::setw(10) << objMalloc
            << "Free=" << std::setw(10) << objFree
            << "Delta=" << (objMalloc - objFree) << std::endl;

        std::cout << std::left << std::setw(30) << "JSON Pool:"
            << "Malloc=" << std::setw(10) << jsonMalloc
            << "Free=" << std::setw(10) << jsonFree
            << "Delta=" << (jsonMalloc - jsonFree) << std::endl;

        std::cout << std::string(70, '=') << std::endl;
    }
}

int main() {
    ignoreSigPipe();
    mosquitto_lib_init();

    std::cout << "\n" << std::string(70, '=') << std::endl;
    std::cout << "?? Gateway Server Starting..." << std::endl;
    std::cout << std::string(70, '=') << std::endl;

    EventLoop loop;
    g_loop = &loop;

    // 1. 启动内存池监控线程（每2秒输出一次统计）
    std::thread monitorThread(monitorMemoryPool, 2.0);
    monitorThread.detach();

    // 2. 创建 MQTT 组件
    MqttClient mqttClient(&loop, "cpp_gateway_client");
    mqttClient.connect("127.0.0.1", 1883);

    // 创建并设置业务处理器
    auto mqttHandler = std::make_shared<MqttForwardHandler>(&mqttClient);
    mqttHandler->setTopic("sensor/data");  // 可选配置

	// 业务线程池（用于异步处理消息）
	ThreadPool workerPool(8, 4);

    // 3. 创建业务层
    GatewayService service;
    service.setMessageHandler(mqttHandler);
	service.setThreadPool(&workerPool);
	
	// 设置 GatewayService 指针到 handler，用于任务完成通知和消息队列调度
	mqttHandler->setGatewayService(&service);

    // 4. 创建 TCP 服务器（使用多Reactor模式）
    TcpServer server(&loop, 2048);

    // 设置子Reactor线程数（根据CPU核心数调整，建议设为CPU核心数-1）
    // 0表示单线程模式，>0表示多线程模式
    int numThreads = 4; // 可以根据实际情况调整
    server.setThreadNum(numThreads);

    // 连接回调
    server.setConnectionCallback([&service](const TcpConnectionPtr& conn) {
        if (conn->connected()) {
            std::cout << "? Client " << conn->fd() << " connected [Thread: "
                << std::this_thread::get_id() << "]" << std::endl;
        }
        else {
            std::cout << "? Client " << conn->fd() << " disconnected [Thread: "
                << std::this_thread::get_id() << "]" << std::endl;
            // 清理该连接的消息队列，避免 fd 重用问题
            service.removeConnQueue(conn->fd());
        }
        });

    // 消息回调
    server.setMessageCallback(
        std::bind(&GatewayService::onTcpMessage, &service,
            std::placeholders::_1, std::placeholders::_2)
    );



    std::cout << "? Gateway started on port 2048" << std::endl;
    std::cout << "?? MQTT broker: 127.0.0.1:1883" << std::endl;
    std::cout << "?? Reactor threads: " << numThreads << " (sub-reactors) + 1 (main-reactor)" << std::endl;
    std::cout << std::string(70, '=') << "\n" << std::endl;

    server.start();
    loop.loop();

    mosquitto_lib_cleanup();
    return 0;
}