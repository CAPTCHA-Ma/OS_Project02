#include "free_chain.h"
#include <cstdio>
#include <cstdint>

FreePartitionChain::FreePartitionChain()
    : head_(nullptr), tail_(nullptr), block_count_(0), total_size_(0) {}

FreePartitionChain::FreePartitionChain(int totalSize)
    : head_(nullptr), tail_(nullptr), block_count_(0), total_size_(totalSize)
{
    // 初始化: 一个空闲块覆盖全部内存
    head_ = new FreeBlock(0, totalSize);
    tail_ = head_;
    block_count_ = 1;
}

FreePartitionChain::~FreePartitionChain()
{
    FreeBlock* curr = head_;
    while (curr) {
        FreeBlock* next = curr->next;
        delete curr;
        curr = next;
    }
    head_ = tail_ = nullptr;
    block_count_ = 0;
}

FreePartitionChain::FreePartitionChain(FreePartitionChain&& other) noexcept
    : head_(other.head_)
    , tail_(other.tail_)
    , block_count_(other.block_count_)
    , total_size_(other.total_size_)
{
    other.head_ = nullptr;
    other.tail_ = nullptr;
    other.block_count_ = 0;
}

FreePartitionChain& FreePartitionChain::operator=(FreePartitionChain&& other) noexcept
{
    if (this != &other) {
        // 释放当前链表
        FreeBlock* curr = head_;
        while (curr) {
            FreeBlock* next = curr->next;
            delete curr;
            curr = next;
        }
        // 接管对方
        head_ = other.head_;
        tail_ = other.tail_;
        block_count_ = other.block_count_;
        total_size_ = other.total_size_;
        other.head_ = nullptr;
        other.tail_ = nullptr;
        other.block_count_ = 0;
    }
    return *this;
}

// ========== 基本查询 ==========

int FreePartitionChain::totalFree() const
{
    int total = 0;
    for (FreeBlock* p = head_; p; p = p->next) {
        total += p->size;
    }
    return total;
}

// ========== 内部辅助: 插入、移除 ==========

void FreePartitionChain::insertBlock(FreeBlock* block)
{
    // 链表保持按 start_addr 升序
    if (!head_) {
        // 空链表
        head_ = tail_ = block;
        block->prev = block->next = nullptr;
        block_count_ = 1;
        return;
    }

    // 找到插入位置: 第一个 start_addr > block->start_addr 的节点
    FreeBlock* curr = head_;
    while (curr && curr->start_addr < block->start_addr) {
        curr = curr->next;
    }

    if (!curr) {
        // 插入尾部
        block->prev = tail_;
        block->next = nullptr;
        tail_->next = block;
        tail_ = block;
    } else {
        // 插入 curr 之前
        block->next = curr;
        block->prev = curr->prev;
        if (curr->prev) {
            curr->prev->next = block;
        } else {
            head_ = block;  // 插入头部
        }
        curr->prev = block;
    }
    block_count_++;
}

void FreePartitionChain::removeBlock(FreeBlock* block)
{
    if (!block) return;

    if (block->prev) {
        block->prev->next = block->next;
    } else {
        head_ = block->next;
    }
    if (block->next) {
        block->next->prev = block->prev;
    } else {
        tail_ = block->prev;
    }
    block_count_--;
    delete block;
}

// ========== 合并相邻空闲块 ==========

FreeBlock* FreePartitionChain::mergeAdjacent(FreeBlock* block)
{
    if (!block) return nullptr;

    // 向后合并: 如果当前块和下一个块相邻，合并
    while (block->next && block->endAddr() >= block->next->start_addr) {
        FreeBlock* next = block->next;
        int new_end = (block->endAddr() > next->endAddr()) ? block->endAddr() : next->endAddr();
        block->size = new_end - block->start_addr;

        // 从链中移除 next
        if (next->next) next->next->prev = block;
        else tail_ = block;
        block->next = next->next;
        block_count_--;
        delete next;
    }

    // 向前合并: 如果前一个块和当前块相邻
    while (block->prev && block->prev->endAddr() >= block->start_addr) {
        FreeBlock* prev = block->prev;
        int new_end = (prev->endAddr() > block->endAddr()) ? prev->endAddr() : block->endAddr();
        prev->size = new_end - prev->start_addr;

        // 从链中移除 block
        if (block->next) block->next->prev = prev;
        else tail_ = prev;
        prev->next = block->next;
        block_count_--;
        delete block;
        block = prev;
    }

    return block;
}

// ========== 查找算法 ==========

FreeBlock* FreePartitionChain::findFirstFit(int size) const
{
    for (FreeBlock* p = head_; p; p = p->next) {
        if (p->size >= size) {
            return p;
        }
    }
    return nullptr;
}

FreeBlock* FreePartitionChain::findBestFit(int size) const
{
    FreeBlock* best = nullptr;
    int best_size = INT32_MAX;

    for (FreeBlock* p = head_; p; p = p->next) {
        if (p->size >= size && p->size < best_size) {
            best = p;
            best_size = p->size;
        }
    }
    return best;
}

// ========== 切割块 ==========

int FreePartitionChain::splitBlock(FreeBlock* block, int request_size)
{
    int alloc_addr = block->start_addr;

    if (block->size == request_size) {
        // 正好相等，整块分配，从链中移除
        removeBlock(block);
    } else {
        // 切割: 从低地址端分配，剩余部分保留
        block->start_addr += request_size;
        block->size -= request_size;
        // block 节点仍在链中，无需变动
    }

    return alloc_addr;
}

// ========== 核心: 分配 ==========

bool FreePartitionChain::allocate(int size, AllocatedBlock& result, bool use_best_fit)
{
    if (size <= 0) return false;

    // 根据算法选择目标块
    FreeBlock* target = use_best_fit ? findBestFit(size) : findFirstFit(size);

    if (!target) {
        return false;  // 无足够连续空间
    }

    // 记录分配信息
    int alloc_addr = splitBlock(target, size);
    result.start_addr = alloc_addr;
    result.size = size;

    return true;
}

// ========== 核心: 回收 ==========

void FreePartitionChain::release(int start_addr, int size)
{
    // 创建新的空闲块并插入链中 (按地址排序)
    FreeBlock* new_block = new FreeBlock(start_addr, size);
    insertBlock(new_block);

    // 合并相邻空闲块
    mergeAdjacent(new_block);
}

// ========== 快照 ==========

std::vector<FreeBlock> FreePartitionChain::snapshot() const
{
    std::vector<FreeBlock> result;
    for (FreeBlock* p = head_; p; p = p->next) {
        result.push_back(*p);
        // 清除指针 (快照不应持有内部指针)
        result.back().prev = nullptr;
        result.back().next = nullptr;
    }
    return result;
}

// ========== 调试输出 ==========

void FreePartitionChain::print() const
{
    printf("===== 空闲分区链 (共 %d 块, 空闲 %d KB) =====\n",
           block_count_, totalFree());
    for (FreeBlock* p = head_; p; p = p->next) {
        printf("  [%3d KB - %3d KB]  大小: %3d KB\n",
               p->start_addr, p->endAddr(), p->size);
    }
    if (!head_) {
        printf("  (空)\n");
    }
    printf("============================================\n");
}
