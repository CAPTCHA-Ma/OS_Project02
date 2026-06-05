#pragma once

#include "types.h"
#include "free_chain.h"
#include <vector>
#include <list>
#include <mutex>

/**
 * @brief 内存管理器 — 系统核心协调器
 *
 * 职责:
 *   - 维护空闲分区链 (FreePartitionChain)
 *   - 管理所有进程的生命周期
 *   - 提供线程安全的分配 / 回收接口
 *   - 支持算法切换
 *   - 支持手动模式与自动演示模式的切换
 *   - 维护模拟时间
 */
class MemoryManager {
public:
    MemoryManager();
    explicit MemoryManager(int totalMemorySize);
    ~MemoryManager() = default;

    // 禁止拷贝
    MemoryManager(const MemoryManager&) = delete;
    MemoryManager& operator=(const MemoryManager&) = delete;

    // ========== 模式切换 ==========

    SimMode getMode() const;
    /// 切换模式会重置所有状态
    void setMode(SimMode mode);

    // ========== 算法切换 ==========

    Algorithm getAlgorithm() const;
    void setAlgorithm(Algorithm algo);

    // ========== 进程操作 (线程安全) ==========

    /**
     * @brief 手动创建进程 (手动模式)
     * @param memory_needed  所需内存 (KB)
     * @return 创建的进程引用 (状态为 RUNNING / FAILED)
     *
     * run_time 设置为 -1 表示不会自动回收。
     */
    const Process& allocateManualProcess(int memory_needed);

    /**
     * @brief 为自动演示模式下的进程分配内存
     * @param pid            进程 ID
     * @param memory_needed  所需内存 (KB)
     * @param arrival_time   到达时间
     * @param run_time       运行时长
     * @return 创建的进程引用
     */
    const Process& allocateAutoProcess(int pid, int memory_needed,
                                       int arrival_time, int run_time);

    /**
     * @brief 回收已分配进程的内存
     * @param pid  进程 ID
     * @return true=回收成功, false=进程未找到或未在运行
     */
    bool releaseProcess(int pid);

    /**
     * @brief 批量添加预生成的进程 (用于自动演示)
     * @param processes  进程列表
     */
    void loadProcesses(const std::vector<Process>& processes);

    /**
     * @brief 推进模拟时间, 处理到达和完成的进程
     *
     * 仅影响自动演示进程 (is_manual=false)。
     * 手动模式进程不会被自动回收。
     */
    void tick(int elapsed_seconds = 1);

    // ========== 状态查询 (线程安全) ==========

    MemoryState getState() const;
    int simulationTime() const;
    bool isAutoRunning() const;
    void setAutoRunning(bool running);

    /// 清空所有状态 (重置)
    void reset();

    // ========== 事件查询 ==========

    std::vector<std::string> drainEvents();

private:
    mutable std::mutex mutex_;          // 线程安全锁

    FreePartitionChain free_chain_;     // 空闲分区链
    Algorithm current_algo_;            // 当前分配算法
    SimMode current_mode_;              // 当前模拟模式

    std::list<Process> all_processes_;           // 所有进程
    std::list<AllocatedBlock> allocated_blocks_; // 已分配块列表
    std::list<Process> failed_processes_;        // 分配失败的进程
    std::list<Process> pending_processes_;       // 等待分配的进程

    int simulation_time_;
    int total_memory_;
    bool auto_running_;
    int next_pid_;                       // 自增进程 ID (手动模式从 1000 开始)

    std::vector<std::string> event_log_;

    // ========== 内部方法 ==========

    void addEvent(const std::string& event);
    Process* findProcess(int pid);
    const Process* findProcess(int pid) const;

    /// 内部通用分配逻辑
    bool allocateInternal(Process& proc);
};
