#include <atomic>
#include <mutex>
#include <vector>
#include <cstdint>
#include <boost/lockfree/stack.hpp>

class MemoryPool {
public:
    MemoryPool(size_t pS, size_t bS, size_t aS = 8);
    ~MemoryPool();

    void* allocate(size_t size);
    void deallocate(void* ptr);

    size_t getMallocCount() const { return mallocCount.load(); }
    size_t getFreeCount() const { return freeCount.load(); }

private:
    void expand();

    size_t pageSize;
    size_t blockSize;
    size_t usablePageSize;
    size_t alignSize;

    // 使用Boost.Lockfree的无锁栈，内部已解决ABA问题
    boost::lockfree::stack<void*> freeList;
    std::vector<void*> pages;
    std::mutex expandMutex;

    // 边界检查（无锁快速逃逸）
    std::atomic<uintptr_t> startAddr{ UINTPTR_MAX };
    std::atomic<uintptr_t> endAddr{ 0 };

    std::atomic<size_t> mallocCount{ 0 };
    std::atomic<size_t> freeCount{ 0 };
};