#pragma once
#include <unordered_map>
#include <mutex>
#include <string>
#include <chrono>

class TokenBucket {
public:
    TokenBucket(double ratePerSec = 100.0, double capacity = 100.0)
        : ratePerSec_(ratePerSec), capacity_(capacity), tokens_(capacity), lastRefill_(std::chrono::steady_clock::now()) {
    }

    bool allow(double cost = 1.0) {
        refill();
        if (tokens_ < cost) {
            return false;
        }
        tokens_ -= cost;
        return true;
    }

private:
    void refill() {
        auto now = std::chrono::steady_clock::now();
        std::chrono::duration<double> elapsed = now - lastRefill_;
        if (elapsed.count() <= 0) {
            return;
        }

        tokens_ += elapsed.count() * ratePerSec_;
        if (tokens_ > capacity_) {
            tokens_ = capacity_;
        }
        lastRefill_ = now;
    }

    double ratePerSec_;
    double capacity_;
    double tokens_;
    std::chrono::steady_clock::time_point lastRefill_;
};

class KeyedRateLimiter {
public:
    KeyedRateLimiter(double ratePerSec, double capacity)
        : ratePerSec_(ratePerSec), capacity_(capacity) {
    }

    bool allow(const std::string& key, double cost = 1.0) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = buckets_.find(key);
        if (it == buckets_.end()) {
            it = buckets_.emplace(key, TokenBucket(ratePerSec_, capacity_)).first;
        }
        return it->second.allow(cost);
    }

private:
    std::mutex mutex_;
    std::unordered_map<std::string, TokenBucket> buckets_;
    double ratePerSec_;
    double capacity_;
};
