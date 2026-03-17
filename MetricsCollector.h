#pragma once
#include <atomic>
#include <chrono>
#include <iostream>
#include <mutex>

class MetricsCollector {
public:
    void onReceived(size_t n = 1) { received_.fetch_add(n, std::memory_order_relaxed); }
    void onAccepted(size_t n = 1) { accepted_.fetch_add(n, std::memory_order_relaxed); }
    void onDropped(size_t n = 1) { dropped_.fetch_add(n, std::memory_order_relaxed); }
    void onRateLimited(size_t n = 1) { rateLimited_.fetch_add(n, std::memory_order_relaxed); }
    void onProcessed(size_t n = 1) { processed_.fetch_add(n, std::memory_order_relaxed); }
    void onProcessError(size_t n = 1) { processErrors_.fetch_add(n, std::memory_order_relaxed); }

    void observeLatencyMs(double latencyMs) {
        latencyTotalUs_.fetch_add(static_cast<uint64_t>(latencyMs * 1000.0), std::memory_order_relaxed);
        latencyCount_.fetch_add(1, std::memory_order_relaxed);
    }

    void maybeReport(size_t activeConnections, size_t queuedMessages) {
        std::lock_guard<std::mutex> lock(reportMutex_);
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - lastReport_);
        if (elapsed < std::chrono::seconds(5)) {
            return;
        }
        lastReport_ = now;

        const auto recv = received_.load(std::memory_order_relaxed);
        const auto accepted = accepted_.load(std::memory_order_relaxed);
        const auto dropped = dropped_.load(std::memory_order_relaxed);
        const auto rateLimited = rateLimited_.load(std::memory_order_relaxed);
        const auto processed = processed_.load(std::memory_order_relaxed);
        const auto errors = processErrors_.load(std::memory_order_relaxed);
        const auto latencyCount = latencyCount_.load(std::memory_order_relaxed);
        const auto latencyTotalUs = latencyTotalUs_.load(std::memory_order_relaxed);
        const double avgLatency = latencyCount == 0 ? 0.0 : (static_cast<double>(latencyTotalUs) / static_cast<double>(latencyCount)) / 1000.0;

        std::cout << "[Metrics] recv=" << recv
            << " accepted=" << accepted
            << " dropped=" << dropped
            << " rateLimited=" << rateLimited
            << " processed=" << processed
            << " processErr=" << errors
            << " avgLatencyMs=" << avgLatency
            << " activeConn=" << activeConnections
            << " queued=" << queuedMessages
            << std::endl;
    }

private:
    std::atomic<size_t> received_{ 0 };
    std::atomic<size_t> accepted_{ 0 };
    std::atomic<size_t> dropped_{ 0 };
    std::atomic<size_t> rateLimited_{ 0 };
    std::atomic<size_t> processed_{ 0 };
    std::atomic<size_t> processErrors_{ 0 };
    std::atomic<uint64_t> latencyTotalUs_{ 0 };
    std::atomic<size_t> latencyCount_{ 0 };
    std::chrono::steady_clock::time_point lastReport_{ std::chrono::steady_clock::now() };
    std::mutex reportMutex_;
};
