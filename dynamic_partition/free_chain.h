#pragma once

#include "types.h"
#include <vector>

/**
 * @brief 空闲分区链 — 双向链表管理空闲内存块
 *
 * 不变量:
 *   - 链表按 start_addr 升序排列
 *   - 相邻的空闲块始终被合并 (无碎片相邻空闲块)
 *   - 初始状态为单个覆盖全部内存的节点
 */
class FreePartitionChain {
public:
    FreePartitionChain();
    explicit FreePartitionChain(int totalSize);
    ~FreePartitionChain();

    // 禁止拷贝 (资源管理)
    FreePartitionChain(const FreePartitionChain&) = delete;
    FreePartitionChain& operator=(const FreePartitionChain&) = delete;

    // 允许移动
    FreePartitionChain(FreePartitionChain&& other) noexcept;
    FreePartitionChain& operator=(FreePartitionChain&& other) noexcept;

    // ========== 基本操作 ==========

    /// 获取链表头指针
    FreeBlock* head() const { return head_; }

    /// 获取链表尾指针
    FreeBlock* tail() const { return tail_; }

    /// 空闲块数量
    int blockCount() const { return block_count_; }

    /// 空闲内存总量
    int totalFree() const;

    /// 链表是否为空
    bool empty() const { return head_ == nullptr; }

    // ========== 核心操作 ==========

    /**
     * @brief 在空闲链中查找并分配一块内存
     * @param size  请求大小 (KB)
     * @param found_block  [out] 被分配块的信息
     * @param use_best_fit  true=最佳适应, false=首次适应
     * @return true=分配成功, false=无足够连续空间
     */
    bool allocate(int size, AllocatedBlock& result, bool use_best_fit);

    /**
     * @brief 回收一块已分配的内存到空闲链
     * @param start_addr  回收块的起始地址
     * @param size        回收块的大小
     *
     * 自动与相邻空闲块合并。
     */
    void release(int start_addr, int size);

    // ========== 查询操作 ==========

    /// 获取所有空闲块快照 (用于 API 返回)
    std::vector<FreeBlock> snapshot() const;

    /// 打印空闲链到控制台 (调试用)
    void print() const;

private:
    FreeBlock* head_;        // 链表头
    FreeBlock* tail_;        // 链表尾
    int block_count_;        // 节点数量
    int total_size_;         // 内存总大小 (用于校验)

    // ========== 内部辅助方法 ==========

    /// 在链表尾部插入节点 (保持升序)
    void insertBlock(FreeBlock* block);

    /// 从链表中移除节点
    void removeBlock(FreeBlock* block);

    /**
     * @brief 尝试与后续空闲块合并
     * @param block  起始块
     * @return 合并后的块 (可能仍是原块)
     *
     * 从 block 开始向后扫描，合并所有相邻空闲块。
     * 返回合并后最前面的那个块。
     */
    FreeBlock* mergeAdjacent(FreeBlock* block);

    /// 查找首次适应: 返回第一个 size >= 需求的块
    FreeBlock* findFirstFit(int size) const;

    /// 查找最佳适应: 返回 size >= 需求 且 size 最小的块
    FreeBlock* findBestFit(int size) const;

    /// 从块中切割出请求大小，剩余部分保留在链中
    /// 返回被切割用于分配的块地址
    int splitBlock(FreeBlock* block, int request_size);
};
