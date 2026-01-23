#include "memorypool.h"
#include <stdexcept>
#include <algorithm>
#include <cstdlib> // aligned_alloc

MemoryPool::MemoryPool(size_t pS, size_t bS, size_t aS)
    : alignSize(aS) {

    // 1. 强制 pageSize 和 alignSize 为 2 的幂
    auto isPowerOfTwo = [](size_t n) { return n > 0 && (n & (n - 1)) == 0; };
    if (!isPowerOfTwo(pS)) throw std::invalid_argument("pageSize must be power of 2");
    if (!isPowerOfTwo(aS)) throw std::invalid_argument("alignSize must be power of 2");

    pageSize = pS;

    // 2. 对齐 blockSize 并确保能存下 Node
    size_t alignedBlockSize = (bS + alignSize - 1) & ~(alignSize - 1);
    blockSize = std::max(alignedBlockSize, sizeof(Node));

    // 3. 计算可用空间。注意：第一个 block 将被用于存放元数据（Magic Number/this）
    usablePageSize = pageSize;
}

MemoryPool::~MemoryPool() {
    for (auto page : pages) {
        // 配合 aligned_alloc 使用 free
        ::free(page);
    }
}

void MemoryPool::expand() {
    std::lock_guard<std::mutex> lock(expandMutex);

    // 二次检查
    if (blockList.load(std::memory_order_relaxed) != nullptr) return;

    // 使用对齐分配：申请 pageSize 大小，并对齐到 pageSize
    // 注意：C++17 std::aligned_alloc 要求 size 是 alignment 的整数倍
    void* page = nullptr;
#ifdef _WIN32
    page = _aligned_malloc(pageSize, pageSize);
#else
    if (posix_memalign(&page, pageSize, pageSize) != 0) page = nullptr;
#endif

    if (!page) throw std::bad_alloc();

    pages.push_back(page);

    // --- 核心改动：在页首存入 this 指针作为所有权标记 ---
    *reinterpret_cast<uintptr_t*>(page) = reinterpret_cast<uintptr_t>(this);

    // 更新地址边界
    uintptr_t pageAddr = reinterpret_cast<uintptr_t>(page);
    uintptr_t oldStart = startAddr.load(std::memory_order_relaxed);
    while (pageAddr < oldStart && !startAddr.compare_exchange_weak(oldStart, pageAddr));

    uintptr_t oldEnd = endAddr.load(std::memory_order_relaxed);
    uintptr_t pageEnd = pageAddr + pageSize;
    while (pageEnd > oldEnd && !endAddr.compare_exchange_weak(oldEnd, pageEnd));

    // 将新页切分并注入无锁栈
    // 注意：从 i = 1 开始，跳过存储标记的第 0 个块
    size_t numBlocks = pageSize / blockSize;
    for (size_t i = 1; i < numBlocks; ++i) {
        Node* newNode = reinterpret_cast<Node*>(reinterpret_cast<char*>(page) + i * blockSize);

        Node* oldHead = blockList.load(std::memory_order_relaxed);
        do {
            newNode->next.store(oldHead, std::memory_order_relaxed);
        } while (!blockList.compare_exchange_weak(oldHead, newNode,
            std::memory_order_release,
            std::memory_order_relaxed));
    }
}

void* MemoryPool::allocate(size_t size) {
    if (size <= blockSize) {
        Node* oldHead = blockList.load(std::memory_order_acquire);
        while (oldHead && !blockList.compare_exchange_weak(oldHead,
            oldHead->next.load(std::memory_order_relaxed),
            std::memory_order_acquire,
            std::memory_order_relaxed)) {
        }

        if (oldHead) {
            mallocCount.fetch_add(1, std::memory_order_relaxed);
            return oldHead;
        }

        expand();
        return allocate(size);
    }
    return ::malloc(size);
}

void MemoryPool::deallocate(void* ptr) {
    if (!ptr) return;

    uintptr_t p = reinterpret_cast<uintptr_t>(ptr);

    // 1. 快速边界判定（无锁）
    if (p >= startAddr.load(std::memory_order_relaxed) &&
        p < endAddr.load(std::memory_order_relaxed)) {

        // 2. 利用 2 的幂特性计算页基址 (O(1))
        uintptr_t pageBase = p & ~(static_cast<uintptr_t>(pageSize) - 1);

        // 3. 检查页首标记：是否属于本内存池
        if (*reinterpret_cast<uintptr_t*>(pageBase) == reinterpret_cast<uintptr_t>(this)) {

            // 验证是否按 blockSize 对齐
            if ((p - pageBase) >= blockSize && (p - pageBase) % blockSize == 0) {
                Node* newNode = static_cast<Node*>(ptr);
                Node* oldHead = blockList.load(std::memory_order_relaxed);
                do {
                    newNode->next.store(oldHead, std::memory_order_relaxed);
                } while (!blockList.compare_exchange_weak(oldHead, newNode,
                    std::memory_order_release,
                    std::memory_order_relaxed));

                freeCount.fetch_add(1, std::memory_order_relaxed);
                return;
            }
        }
    }

    // 4. 不属于本池，正常释放
    ::free(ptr);
}