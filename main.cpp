#include <iostream>
#include <signal.h>
#include <sys/socket.h>
#include "EventLoop.h"
#include "TcpServer.h"
#include "MqttClient.h"
#include "GatewayService.h"

// 忽略 SIGPIPE
void ignoreSigPipe() {
    signal(SIGPIPE, SIG_IGN);
}

EventLoop* g_loop = nullptr;

int main() {
    ignoreSigPipe();

    mosquitto_lib_init();

    EventLoop loop;
    g_loop = &loop;

    // 1. 创建 MQTT 组件
    MqttClient mqttClient(&loop, "cpp_gateway_client");
    mqttClient.connect("127.0.0.1", 1883); // 请修改为你的 MQTT Broker IP

    // 2. 创建 业务层
    GatewayService service(&mqttClient);

    // 3. 创建 TCP 服务器
    TcpServer server(&loop, 2048);

    server.setConnectionCallback([](const TcpConnectionPtr& conn) {
        if (conn->connected())
            std::cout << "Client " << conn->fd() << " connected.\n";
        else
            std::cout << "Client " << conn->fd() << " disconnected.\n";
        });

    // 4. 绑定业务回调
    server.setMessageCallback(
        std::bind(&GatewayService::onTcpMessage, &service,
            std::placeholders::_1, std::placeholders::_2)
    );

    std::cout << "Gateway started on port 2048...\n";

    server.start();
    loop.loop();

    mosquitto_lib_cleanup();
    return 0;
}