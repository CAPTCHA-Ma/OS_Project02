#pragma once

#include "types.h"
#include <vector>
#include <deque>
#include <mutex>
#include <string>

/**
 * @brief 请求调页内存管理器
 *
 * 管理 4 个内存块 (页框)、32 页页表、320 条指令的执行过程。
 * 支持 FIFO 和 LRU 两种页面置换算法。
 *
 * 使用方式:
 *   1. 调用 init(sequence) 加载指令序列
 *   2. 重复调用 step() 逐条执行
 *   3. 调用 getState() 获取当前状态供前端展示
 */
class PagingManager {
public:
    PagingManager();
    ~PagingManager() = default;

    // 禁止拷贝
    PagingManager(const PagingManager&) = delete;
    PagingManager& operator=(const PagingManager&) = delete;

    // ========== 初始化 / 重置 ==========

    /// 加载指令序列并初始化页表/内存块
    void init(const std::vector<int>& sequence);

    /// 重置所有状态 (保留算法设置)
    void reset();

    // ========== 执行控制 ==========

    /**
     * @brief 执行一条指令
     * @return 0=正常命中, 1=缺页调入(无换出), 2=缺页置换(有换出)
     */
    int step();

    /// 是否已执行完所有 320 条指令
    bool isFinished() const;

    // ========== 算法切换 ==========

    void setAlgorithm(PageAlgorithm algo);
    PageAlgorithm getAlgorithm() const;

    // ========== 状态查询 ==========

    PagingState getState() const;

    int currentStep() const;
    double faultRate() const;
    int pageFaults() const;
    int totalAccesses() const;

private:
    mutable std::mutex mutex_;

    PageAlgorithm algo_;
    std::vector<int> sequence_;          // 指令序列
    std::vector<PageTableEntry> page_table_; // 32 项页表
    MemoryFrame frames_[PAGING_FRAME_COUNT]; // 4 个内存块

    int seq_index_;       // 当前在指令序列中的位置
    int step_count_;      // 已执行步数
    int page_faults_;     // 缺页总次数
    bool running_;        // 是否运行中
    bool finished_;       // 是否已完成
    std::vector<bool> executed_addrs_; // 320条: 记录哪些地址已执行

    // FIFO 队列: 记录内存块的装入顺序
    std::deque<int> fifo_queue_;

    // 事件信息
    int evicted_page_;
    int loaded_page_;
    bool had_page_fault_;
    std::string last_event_;

    // ========== 内部方法 ==========

    /// 查找空闲内存块, 返回 frame_no; -1 表示已满
    int findEmptyFrame();

    /// FIFO: 返回最早装入的 frame_no
    int findFIFOVictim();

    /// LRU: 返回最久未访问的 frame_no
    int findLRUVictim();

    /// 将页加载到指定内存块
    void loadPage(int page_no, int frame_no);

    /// 从内存块中换出页
    void evictPage(int frame_no);

    /// 记录事件
    void setEvent(const std::string& evt, int evicted, int loaded, bool fault);
};
