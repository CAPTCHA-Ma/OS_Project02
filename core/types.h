#pragma once

#include <string>
#include <vector>

// ============================================================
// 全局常量
// ============================================================

/// 初始可用内存总大小 (单位: KB)
constexpr int TOTAL_MEMORY_SIZE = 640;

/// 自动演示相关的时间范围 (单位: 秒)
constexpr int AUTO_ARRIVAL_MIN = 1;   // 进程到达最小间隔
constexpr int AUTO_ARRIVAL_MAX = 5;   // 进程到达最大间隔
constexpr int AUTO_RUNTIME_MIN = 5;   // 进程最短运行时间
constexpr int AUTO_RUNTIME_MAX = 20;  // 进程最长运行时间
constexpr int AUTO_MEM_MIN = 20;      // 进程最小内存需求 (KB)
constexpr int AUTO_MEM_MAX = 200;     // 进程最大内存需求 (KB)

/// 自动演示生成的进程总数
constexpr int AUTO_PROCESS_COUNT = 30;


// ============================================================
// 模拟模式枚举
// ============================================================

enum class SimMode {
    MANUAL = 0,  // 手动模式：用户自行创建/释放进程，无时间概念
    AUTO = 1     // 自动演示模式：计时器驱动，进程有到达时间和运行时长
};

inline const char* simModeName(SimMode m) {
    switch (m) {
        case SimMode::MANUAL: return "手动模式";
        case SimMode::AUTO:   return "自动演示模式";
        default:              return "未知";
    }
}


// ============================================================
// 分配算法枚举
// ============================================================

enum class Algorithm {
    FIRST_FIT = 0,
    BEST_FIT = 1
};

inline const char* algorithmName(Algorithm algo) {
    switch (algo) {
        case Algorithm::FIRST_FIT: return "首次适应 (First Fit)";
        case Algorithm::BEST_FIT:  return "最佳适应 (Best Fit)";
        default:                   return "未知";
    }
}


// ============================================================
// 进程状态枚举
// ============================================================

enum class ProcessStatus {
    WAITING,    // 等待分配 (已到达但内存不足)
    RUNNING,    // 已分配内存，正在运行
    FINISHED,   // 运行结束，内存已回收
    FAILED      // 分配失败 (内存不足，无法满足)
};

inline const char* statusName(ProcessStatus s) {
    switch (s) {
        case ProcessStatus::WAITING:  return "等待中";
        case ProcessStatus::RUNNING:  return "运行中";
        case ProcessStatus::FINISHED: return "已完成";
        case ProcessStatus::FAILED:   return "分配失败";
        default:                      return "未知";
    }
}


// ============================================================
// 空闲分区节点 (双向链表节点)
// ============================================================

struct FreeBlock {
    int start_addr;      // 空闲块起始地址 (KB)
    int size;            // 空闲块大小 (KB)
    FreeBlock* prev;     // 前驱指针
    FreeBlock* next;     // 后继指针

    FreeBlock(int addr = 0, int sz = 0, FreeBlock* p = nullptr, FreeBlock* n = nullptr)
        : start_addr(addr), size(sz), prev(p), next(n) {}

    /// 该块的结束地址 (不含)
    int endAddr() const { return start_addr + size; }
};


// ============================================================
// 已分配内存块
// ============================================================

struct AllocatedBlock {
    int start_addr;      // 起始地址 (KB)
    int size;            // 分配大小 (KB)
    int pid;             // 所属进程 ID

    AllocatedBlock(int addr = 0, int sz = 0, int id = -1)
        : start_addr(addr), size(sz), pid(id) {}

    int endAddr() const { return start_addr + size; }
};


// ============================================================
// 进程控制块 (PCB)
// ============================================================

struct Process {
    int pid;                    // 进程 ID
    int arrival_time;           // 到达时间 (秒, 相对于模拟开始)
    int run_time;               // 总运行时间 (秒); -1 表示手动模式 (不会自动回收)
    int remaining_time;         // 剩余运行时间 (秒); -1 表示手动模式
    int memory_needed;          // 所需内存大小 (KB)
    int allocated_addr;         // 分配到的起始地址 (-1 表示未分配)
    ProcessStatus status;       // 当前状态
    bool is_manual;             // 是否为手动创建的进程 (手动模式不自动回收)

    Process(int id = -1, int arr = 0, int run = 0, int mem = 0)
        : pid(id)
        , arrival_time(arr)
        , run_time(run)
        , remaining_time(run)
        , memory_needed(mem)
        , allocated_addr(-1)
        , status(ProcessStatus::WAITING)
        , is_manual(false)
    {}
};


// ============================================================
// 系统状态快照 (用于 API 返回给前端)
// ============================================================

struct MemoryState {
    Algorithm current_algo;
    SimMode sim_mode;                 // 当前模拟模式
    int total_memory;
    int free_memory;                  // 空闲内存总量
    int used_memory;                  // 已用内存总量
    int simulation_time;              // 当前模拟时间 (秒)
    bool auto_running;                // 自动演示是否运行中

    std::vector<FreeBlock> free_blocks;           // 空闲分区快照
    std::vector<AllocatedBlock> allocated_blocks; // 已分配块快照
    std::vector<Process> processes;               // 所有进程 (含等待/运行/失败/完成)
};


// ============================================================
// ============================================================
//  请求调页 (Demand Paging) 相关数据结构
// ============================================================
// ============================================================

/// 请求调页常量
constexpr int PAGING_TOTAL_INSTRUCTIONS = 320;   // 总指令数
constexpr int PAGING_INSTRUCTIONS_PER_PAGE = 10; // 每页指令数
constexpr int PAGING_TOTAL_PAGES = 32;           // 总页数 (320/10)
constexpr int PAGING_FRAME_COUNT = 4;            // 内存块数

/// 页面置换算法
enum class PageAlgorithm {
    FIFO = 0,
    LRU = 1
};

inline const char* pageAlgoName(PageAlgorithm a) {
    switch (a) {
        case PageAlgorithm::FIFO: return "FIFO";
        case PageAlgorithm::LRU:  return "LRU";
        default:                  return "未知";
    }
}


/// 页表项
struct PageTableEntry {
    int page_no;           // 页号 (0~31)
    int frame_no;          // 所在内存块号 (-1 表示不在内存)
    bool valid;            // 是否在内存中
    int load_time;         // 装入时刻 (步数, 用于FIFO)
    int last_access_time;  // 最近访问时刻 (步数, 用于LRU)

    PageTableEntry(int pn = -1)
        : page_no(pn), frame_no(-1), valid(false)
        , load_time(-1), last_access_time(-1) {}
};


/// 内存块 (页框)
struct MemoryFrame {
    int frame_no;          // 块号 (0~3)
    int page_no;           // 当前装入的页号 (-1 表示空)
    bool is_current;       // 是否包含当前正在执行的指令

    MemoryFrame(int fn = -1)
        : frame_no(fn), page_no(-1), is_current(false) {}
};


/// 单条指令信息
struct Instruction {
    int addr;              // 逻辑地址 (0~319)
    int page_no;           // 所在页号
    int offset;            // 页内偏移 (0~9)
    int physical_addr;     // 物理地址 = frame_no * 10 + offset, -1 表示缺页
    bool is_current;       // 是否为当前正在执行的指令
};


/// 请求调页系统完整状态 (API 返回)
struct PagingState {
    PageAlgorithm algorithm;
    int total_instructions;
    int total_pages;
    int frame_count;

    std::vector<MemoryFrame> frames;              // 4个内存块
    std::vector<PageTableEntry> page_table;       // 32项页表
    Instruction current_instruction;               // 当前指令
    int current_step;                              // 当前步数 (0-based)

    int total_accesses;          // 总访问次数
    int page_faults;             // 缺页次数
    double fault_rate;           // 缺页率 (百分比)

    std::vector<int> instruction_sequence;  // 全部320条指令序列
    int seq_index;                           // 当前在序列中的位置
    bool running;                            // 自动执行是否运行中
    bool finished;                           // 是否已执行完320条

    std::vector<bool> executed_addrs;  // 320条: 每条指令是否已执行过

    // 最近一次置换信息 (用于前端展示)
    int evicted_page;           // 被换出的页 (-1 表示无)
    int loaded_page;            // 刚调入的页 (-1 表示无)
    bool had_page_fault;        // 上一步是否发生缺页
    std::string last_event;     // 最近事件描述

    int speed_ms;               // 自动执行速度 (指令间隔毫秒)
};
