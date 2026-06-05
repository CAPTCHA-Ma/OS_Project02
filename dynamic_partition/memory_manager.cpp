#include "memory_manager.h"
#include "algorithms.h"
#include <cstdio>

MemoryManager::MemoryManager()
    : free_chain_(TOTAL_MEMORY_SIZE)
    , current_algo_(Algorithm::FIRST_FIT)
    , current_mode_(SimMode::MANUAL)
    , simulation_time_(0)
    , total_memory_(TOTAL_MEMORY_SIZE)
    , auto_running_(false)
    , next_pid_(1000)
{}

MemoryManager::MemoryManager(int totalMemorySize)
    : free_chain_(totalMemorySize)
    , current_algo_(Algorithm::FIRST_FIT)
    , current_mode_(SimMode::MANUAL)
    , simulation_time_(0)
    , total_memory_(totalMemorySize)
    , auto_running_(false)
    , next_pid_(1000)
{}

// ========== 模式切换 ==========

SimMode MemoryManager::getMode() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return current_mode_;
}

void MemoryManager::setMode(SimMode mode)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (current_mode_ == mode) return;

    // 切换模式时重置所有状态
    current_mode_ = mode;
    free_chain_ = FreePartitionChain(total_memory_);
    current_algo_ = Algorithm::FIRST_FIT;
    all_processes_.clear();
    allocated_blocks_.clear();
    failed_processes_.clear();
    pending_processes_.clear();
    event_log_.clear();
    simulation_time_ = 0;
    auto_running_ = false;

    if (mode == SimMode::MANUAL) {
        next_pid_ = 1000;  // 手动模式的 PID 从 1000 开始
    } else {
        next_pid_ = 1;     // 自动模式的 PID 从 1 开始
    }

    char buf[128];
    snprintf(buf, sizeof(buf), "[系统] 已切换到%s", simModeName(mode));
    printf("%s\n", buf);
    addEvent(buf);
}

// ========== 算法切换 ==========

Algorithm MemoryManager::getAlgorithm() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return current_algo_;
}

void MemoryManager::setAlgorithm(Algorithm algo)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (current_algo_ != algo) {
        current_algo_ = algo;
        std::string msg = std::string("[系统] 算法切换为: ") + algorithmName(algo);
        printf("%s\n", msg.c_str());
        addEvent(msg);
    }
}

// ========== 通用内部分配 ==========

bool MemoryManager::allocateInternal(Process& proc)
{
    bool use_bf = (current_algo_ == Algorithm::BEST_FIT);
    if (use_bf) {
        return bestFit(free_chain_, proc);
    } else {
        return firstFit(free_chain_, proc);
    }
}

// ========== 手动模式分配 ==========

const Process& MemoryManager::allocateManualProcess(int memory_needed)
{
    std::lock_guard<std::mutex> lock(mutex_);

    int pid = next_pid_++;
    Process proc(pid, 0, -1, memory_needed);  // run_time = -1 表示手动
    proc.is_manual = true;

    bool success = allocateInternal(proc);

    if (success) {
        allocated_blocks_.push_back(AllocatedBlock(proc.allocated_addr,
                                                    proc.memory_needed, proc.pid));
        char buf[256];
        snprintf(buf, sizeof(buf),
                 "[分配成功] 进程 P%d: 地址 %dKB, 大小 %dKB (%s, %s)",
                 pid, proc.allocated_addr, proc.memory_needed,
                 algorithmName(current_algo_), "手动创建");
        printf("%s\n", buf);
        addEvent(buf);
    } else {
        failed_processes_.push_back(proc);
        char buf[256];
        snprintf(buf, sizeof(buf),
                 "[分配失败] 进程 P%d: 需要 %dKB, 空闲 %dKB (%s, %s)",
                 pid, memory_needed, free_chain_.totalFree(),
                 algorithmName(current_algo_), "手动创建");
        printf("%s\n", buf);
        addEvent(buf);
    }

    all_processes_.push_back(proc);
    return all_processes_.back();
}

// ========== 自动模式分配 ==========

const Process& MemoryManager::allocateAutoProcess(int pid, int memory_needed,
                                                   int arrival_time, int run_time)
{
    std::lock_guard<std::mutex> lock(mutex_);

    Process proc(pid, arrival_time, run_time, memory_needed);
    proc.is_manual = false;

    bool success = allocateInternal(proc);

    if (success) {
        allocated_blocks_.push_back(AllocatedBlock(proc.allocated_addr,
                                                    proc.memory_needed, proc.pid));
        char buf[256];
        snprintf(buf, sizeof(buf),
                 "[分配成功] 进程 P%d: 地址 %dKB, 大小 %dKB, 运行 %ds (%s)",
                 pid, proc.allocated_addr, proc.memory_needed, run_time,
                 algorithmName(current_algo_));
        printf("%s\n", buf);
        addEvent(buf);
    } else {
        failed_processes_.push_back(proc);
        char buf[256];
        snprintf(buf, sizeof(buf),
                 "[分配失败] 进程 P%d: 需要 %dKB, 空闲 %dKB (%s)",
                 pid, memory_needed, free_chain_.totalFree(),
                 algorithmName(current_algo_));
        printf("%s\n", buf);
        addEvent(buf);
    }

    all_processes_.push_back(proc);
    return all_processes_.back();
}

// ========== 进程回收 ==========

bool MemoryManager::releaseProcess(int pid)
{
    std::lock_guard<std::mutex> lock(mutex_);

    Process* proc = findProcess(pid);
    if (!proc) {
        fprintf(stderr, "[回收] 进程 P%d 未找到\n", pid);
        return false;
    }

    if (proc->status != ProcessStatus::RUNNING) {
        fprintf(stderr, "[回收] 进程 P%d 未在运行状态 (当前: %s)\n",
                pid, statusName(proc->status));
        return false;
    }

    // 回收内存到空闲链
    free_chain_.release(proc->allocated_addr, proc->memory_needed);
    proc->status = ProcessStatus::FINISHED;
    proc->allocated_addr = -1;

    // 从已分配列表中移除
    allocated_blocks_.remove_if([pid](const AllocatedBlock& blk) {
        return blk.pid == pid;
    });

    char buf[256];
    snprintf(buf, sizeof(buf),
             "[回收成功] 进程 P%d: 释放 %dKB 内存", pid, proc->memory_needed);
    printf("%s\n", buf);
    addEvent(buf);

    // 回收后，尝试为等待中的进程分配
    bool use_bf = (current_algo_ == Algorithm::BEST_FIT);
    auto it = pending_processes_.begin();
    while (it != pending_processes_.end()) {
        Process& waiting = *it;
        bool success = false;
        if (use_bf) {
            success = bestFit(free_chain_, waiting);
        } else {
            success = firstFit(free_chain_, waiting);
        }

        if (success) {
            allocated_blocks_.push_back(AllocatedBlock(waiting.allocated_addr,
                                                        waiting.memory_needed,
                                                        waiting.pid));
            Process* ap = findProcess(waiting.pid);
            if (ap) {
                ap->status = ProcessStatus::RUNNING;
                ap->allocated_addr = waiting.allocated_addr;
            }

            char buf2[256];
            snprintf(buf2, sizeof(buf2),
                     "[延迟分配] 等待进程 P%d 现已分配: 地址 %dKB, 大小 %dKB",
                     waiting.pid, waiting.allocated_addr, waiting.memory_needed);
            addEvent(buf2);

            it = pending_processes_.erase(it);
        } else {
            ++it;
        }
    }

    return true;
}

// ========== 批量加载进程 ==========

void MemoryManager::loadProcesses(const std::vector<Process>& processes)
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& p : processes) {
        all_processes_.push_back(p);
        if (p.pid >= next_pid_) {
            next_pid_ = p.pid + 1;
        }
    }
}

// ========== 时间推进 (自动演示核心) ==========

void MemoryManager::tick(int elapsed_seconds)
{
    std::lock_guard<std::mutex> lock(mutex_);

    // 手动模式不推进时间
    if (current_mode_ != SimMode::AUTO) return;

    simulation_time_ += elapsed_seconds;
    bool use_bf = (current_algo_ == Algorithm::BEST_FIT);

    // 1. 处理到达的进程
    for (auto& proc : all_processes_) {
        if (proc.is_manual) continue;  // 跳过手动创建的进程
        if (proc.status == ProcessStatus::WAITING &&
            proc.arrival_time == simulation_time_) {

            bool success = false;
            if (use_bf) {
                success = bestFit(free_chain_, proc);
            } else {
                success = firstFit(free_chain_, proc);
            }

            if (success) {
                allocated_blocks_.push_back(AllocatedBlock(proc.allocated_addr,
                                                            proc.memory_needed,
                                                            proc.pid));
                char buf[256];
                snprintf(buf, sizeof(buf),
                         "[t=%ds] 进程 P%d 到达并分配: 地址 %dKB, 大小 %dKB",
                         simulation_time_, proc.pid,
                         proc.allocated_addr, proc.memory_needed);
                addEvent(buf);
            } else {
                proc.status = ProcessStatus::WAITING;
                pending_processes_.push_back(proc);
                char buf[256];
                snprintf(buf, sizeof(buf),
                         "[t=%ds] 进程 P%d 到达但内存不足, 等待中 (需 %dKB)",
                         simulation_time_, proc.pid, proc.memory_needed);
                addEvent(buf);
            }
        }
    }

    // 2. 处理完成的进程 (只处理自动进程)
    auto it = allocated_blocks_.begin();
    while (it != allocated_blocks_.end()) {
        Process* proc = findProcess(it->pid);
        if (proc && proc->status == ProcessStatus::RUNNING && !proc->is_manual) {
            proc->remaining_time -= elapsed_seconds;
            if (proc->remaining_time <= 0) {
                free_chain_.release(proc->allocated_addr, proc->memory_needed);
                proc->status = ProcessStatus::FINISHED;
                proc->allocated_addr = -1;

                char buf[256];
                snprintf(buf, sizeof(buf),
                         "[t=%ds] 进程 P%d 运行完成, 释放 %dKB 内存",
                         simulation_time_, proc->pid, proc->memory_needed);
                addEvent(buf);

                it = allocated_blocks_.erase(it);
                continue;
            }
        }
        ++it;
    }

    // 3. 尝试为等待进程分配
    auto wit = pending_processes_.begin();
    while (wit != pending_processes_.end()) {
        Process& waiting = *wit;
        bool success = false;
        if (use_bf) {
            success = bestFit(free_chain_, waiting);
        } else {
            success = firstFit(free_chain_, waiting);
        }

        if (success) {
            allocated_blocks_.push_back(AllocatedBlock(waiting.allocated_addr,
                                                        waiting.memory_needed,
                                                        waiting.pid));
            Process* ap = findProcess(waiting.pid);
            if (ap) {
                ap->status = ProcessStatus::RUNNING;
                ap->allocated_addr = waiting.allocated_addr;
            }

            char buf2[256];
            snprintf(buf2, sizeof(buf2),
                     "[t=%ds] 等待进程 P%d 获得内存: 地址 %dKB, 大小 %dKB",
                     simulation_time_, waiting.pid,
                     waiting.allocated_addr, waiting.memory_needed);
            addEvent(buf2);

            wit = pending_processes_.erase(wit);
        } else {
            ++wit;
        }
    }

    // 4. 时间推进事件
    char tick_msg[64];
    snprintf(tick_msg, sizeof(tick_msg), "[t=%ds] 时间推进", simulation_time_);
    addEvent(tick_msg);
}

// ========== 状态查询 ==========

MemoryState MemoryManager::getState() const
{
    std::lock_guard<std::mutex> lock(mutex_);

    MemoryState state;
    state.current_algo = current_algo_;
    state.sim_mode = current_mode_;
    state.total_memory = total_memory_;
    state.free_memory = free_chain_.totalFree();
    state.used_memory = total_memory_ - state.free_memory;
    state.simulation_time = simulation_time_;
    state.auto_running = auto_running_;

    state.free_blocks = free_chain_.snapshot();

    for (const auto& blk : allocated_blocks_) {
        state.allocated_blocks.push_back(blk);
    }

    for (const auto& proc : all_processes_) {
        state.processes.push_back(proc);
    }

    return state;
}

int MemoryManager::simulationTime() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return simulation_time_;
}

bool MemoryManager::isAutoRunning() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return auto_running_;
}

void MemoryManager::setAutoRunning(bool running)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto_running_ = running;
    if (running) {
        addEvent("[系统] 自动演示开始");
    } else {
        addEvent("[系统] 自动演示停止");
    }
}

void MemoryManager::reset()
{
    std::lock_guard<std::mutex> lock(mutex_);

    free_chain_ = FreePartitionChain(total_memory_);
    current_algo_ = Algorithm::FIRST_FIT;
    all_processes_.clear();
    allocated_blocks_.clear();
    failed_processes_.clear();
    pending_processes_.clear();
    event_log_.clear();
    simulation_time_ = 0;
    auto_running_ = false;
    // 保持 current_mode_ 不变，保持 next_pid_ 不变
    if (current_mode_ == SimMode::MANUAL) {
        next_pid_ = 1000;
    } else {
        next_pid_ = 1;
    }
}

// ========== 事件管理 ==========

std::vector<std::string> MemoryManager::drainEvents()
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> events;
    events.swap(event_log_);
    return events;
}

void MemoryManager::addEvent(const std::string& event)
{
    event_log_.push_back(event);
    if (event_log_.size() > 1000) {
        event_log_.erase(event_log_.begin());
    }
}

// ========== 内部查找 ==========

Process* MemoryManager::findProcess(int pid)
{
    for (auto& p : all_processes_) {
        if (p.pid == pid) return &p;
    }
    return nullptr;
}

const Process* MemoryManager::findProcess(int pid) const
{
    for (const auto& p : all_processes_) {
        if (p.pid == pid) return &p;
    }
    return nullptr;
}

