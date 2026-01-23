#include <iostream>
#include <signal.h>
#include <thread>
#include <iomanip>
#include "EventLoop.h"
#include "TcpServer.h"
#include "MqttClient.h"
#include "GatewayService.h"
#include "MemoryPoolManager.h"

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
        std::cout << "📊 Memory Pool Statistics" << std::endl;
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
    std::cout << "🚀 Gateway Server Starting..." << std::endl;
    std::cout << std::string(70, '=') << std::endl;

    EventLoop loop;
    g_loop = &loop;

    // 1. 启动内存池监控线程（每2秒输出一次统计）
    std::thread monitorThread(monitorMemoryPool, 2.0);
    monitorThread.detach();

    // 2. 创建 MQTT 组件
    MqttClient mqttClient(&loop, "cpp_gateway_client");
    mqttClient.connect("127.0.0.1", 1883);

    // 3. 创建业务层
    GatewayService service(&mqttClient);

    // 4. 创建 TCP 服务器
    TcpServer server(&loop, 2048);

    // 连接回调
    server.setConnectionCallback([](const TcpConnectionPtr& conn) {
        if (conn->connected()) {
            std::cout << "✓ Client " << conn->fd() << " connected" << std::endl;
        } else {
            std::cout << "✗ Client " << conn->fd() << " disconnected" << std::endl;
        }
    });

    // 消息回调
    server.setMessageCallback(
        std::bind(&GatewayService::onTcpMessage, &service,
            std::placeholders::_1, std::placeholders::_2)
    );



    std::cout << "✅ Gateway started on port 2048" << std::endl;
    std::cout << "📡 MQTT broker: 127.0.0.1:1883" << std::endl;
    std::cout << std::string(70, '=') << "\n" << std::endl;

    server.start();
    loop.loop();

    mosquitto_lib_cleanup();
    return 0;
}