#include "paging_manager.h"
#include <cstdio>
#include <algorithm>
#include <cstdint>

PagingManager::PagingManager()
    : algo_(PageAlgorithm::FIFO)
    , seq_index_(0)
    , step_count_(0)
    , page_faults_(0)
    , running_(false)
    , finished_(false)
    , evicted_page_(-1)
    , loaded_page_(-1)
    , had_page_fault_(false)
{
    // 初始化页表 (32 项)
    for (int i = 0; i < PAGING_TOTAL_PAGES; i++) {
        page_table_.push_back(PageTableEntry(i));
    }
    // 初始化内存块 (4 个)
    for (int i = 0; i < PAGING_FRAME_COUNT; i++) {
        frames_[i] = MemoryFrame(i);
    }
    // 初始化已执行标记 (320条)
    executed_addrs_.resize(PAGING_TOTAL_INSTRUCTIONS, false);
}

// ========== 初始化 ==========

void PagingManager::init(const std::vector<int>& sequence)
{
    std::lock_guard<std::mutex> lock(mutex_);

    sequence_ = sequence;
    seq_index_ = 0;
    step_count_ = 0;
    page_faults_ = 0;
    running_ = false;
    finished_ = false;
    fifo_queue_.clear();
    evicted_page_ = -1;
    loaded_page_ = -1;
    had_page_fault_ = false;
    last_event_.clear();

    // 重置页表
    for (int i = 0; i < PAGING_TOTAL_PAGES; i++) {
        page_table_[i] = PageTableEntry(i);
    }
    // 重置内存块
    for (int i = 0; i < PAGING_FRAME_COUNT; i++) {
        frames_[i] = MemoryFrame(i);
    }
    // 重置已执行标记
    executed_addrs_.assign(PAGING_TOTAL_INSTRUCTIONS, false);

    printf("[Paging] 初始化: %zu 条指令, %d 页, %d 内存块\n",
           sequence_.size(), PAGING_TOTAL_PAGES, PAGING_FRAME_COUNT);
}

void PagingManager::reset()
{
    std::lock_guard<std::mutex> lock(mutex_);

    sequence_.clear();
    seq_index_ = 0;
    step_count_ = 0;
    page_faults_ = 0;
    running_ = false;
    finished_ = false;
    fifo_queue_.clear();
    evicted_page_ = -1;
    loaded_page_ = -1;
    had_page_fault_ = false;
    last_event_.clear();

    for (int i = 0; i < PAGING_TOTAL_PAGES; i++) {
        page_table_[i] = PageTableEntry(i);
    }
    for (int i = 0; i < PAGING_FRAME_COUNT; i++) {
        frames_[i] = MemoryFrame(i);
    }
    executed_addrs_.assign(PAGING_TOTAL_INSTRUCTIONS, false);
}

// ========== 算法切换 ==========

void PagingManager::setAlgorithm(PageAlgorithm algo)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (algo_ != algo) {
        algo_ = algo;
        printf("[Paging] 算法切换为: %s\n", pageAlgoName(algo));
    }
}

PageAlgorithm PagingManager::getAlgorithm() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return algo_;
}

// ========== 内部: 查找 ==========

int PagingManager::findEmptyFrame()
{
    for (int i = 0; i < PAGING_FRAME_COUNT; i++) {
        if (frames_[i].page_no < 0) return i;
    }
    return -1;
}

int PagingManager::findFIFOVictim()
{
    // fifo_queue_ 记录 frame_no 的装入顺序, 队首是最早装入的
    if (!fifo_queue_.empty()) {
        return fifo_queue_.front();
    }
    // 降级: 找 load_time 最小的
    int victim = 0;
    int min_time = INT32_MAX;
    for (int i = 0; i < PAGING_FRAME_COUNT; i++) {
        int pn = frames_[i].page_no;
        if (pn >= 0 && page_table_[pn].load_time < min_time) {
            min_time = page_table_[pn].load_time;
            victim = i;
        }
    }
    return victim;
}

int PagingManager::findLRUVictim()
{
    // 找 last_access_time 最小的 (最久未访问)
    int victim = 0;
    int min_time = INT32_MAX;
    for (int i = 0; i < PAGING_FRAME_COUNT; i++) {
        int pn = frames_[i].page_no;
        if (pn >= 0 && page_table_[pn].last_access_time < min_time) {
            min_time = page_table_[pn].last_access_time;
            victim = i;
        }
    }
    return victim;
}

// ========== 内部: 加载/换出 ==========

void PagingManager::loadPage(int page_no, int frame_no)
{
    frames_[frame_no].page_no = page_no;
    frames_[frame_no].is_current = true;

    page_table_[page_no].valid = true;
    page_table_[page_no].frame_no = frame_no;
    page_table_[page_no].load_time = step_count_;
    page_table_[page_no].last_access_time = step_count_;

    // 更新 FIFO 队列
    if (algo_ == PageAlgorithm::FIFO) {
        // 移除旧记录 (如果之前在其他位置)
        auto it = std::find(fifo_queue_.begin(), fifo_queue_.end(), frame_no);
        if (it != fifo_queue_.end()) fifo_queue_.erase(it);
        fifo_queue_.push_back(frame_no);
    }
}

void PagingManager::evictPage(int frame_no)
{
    int old_page = frames_[frame_no].page_no;
    if (old_page < 0) return;

    page_table_[old_page].valid = false;
    page_table_[old_page].frame_no = -1;
    page_table_[old_page].load_time = -1;

    frames_[frame_no].page_no = -1;
    frames_[frame_no].is_current = false;

    evicted_page_ = old_page;
}

void PagingManager::setEvent(const std::string& evt, int evicted, int loaded, bool fault)
{
    last_event_ = evt;
    evicted_page_ = evicted;
    loaded_page_ = loaded;
    had_page_fault_ = fault;
}

// ========== 核心: 执行一条指令 ==========

int PagingManager::step()
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (finished_ || seq_index_ >= (int)sequence_.size()) {
        finished_ = true;
        running_ = false;
        return -1;
    }

    // 清除上一帧的 current 标记
    for (int i = 0; i < PAGING_FRAME_COUNT; i++) {
        frames_[i].is_current = false;
    }
    evicted_page_ = -1;
    loaded_page_ = -1;
    had_page_fault_ = false;

    int addr = sequence_[seq_index_];
    int page_no = addr / PAGING_INSTRUCTIONS_PER_PAGE;

    step_count_++;

    int result = 0;  // 0=命中

    if (page_table_[page_no].valid) {
        // ---- 页已在内存: 命中 ----
        page_table_[page_no].last_access_time = step_count_;

        // LRU: 更新访问时间即可

        // 标记当前所在块
        int fn = page_table_[page_no].frame_no;
        frames_[fn].is_current = true;

        char buf[128];
        snprintf(buf, sizeof(buf),
                 "[命中] 指令 %d (页%d, 块%d) | 物理地址 %d",
                 addr, page_no, fn, fn * PAGING_INSTRUCTIONS_PER_PAGE + (addr % PAGING_INSTRUCTIONS_PER_PAGE));
        setEvent(buf, -1, -1, false);
    } else {
        // ---- 缺页 ----
        page_faults_++;

        int frame_no = findEmptyFrame();

        if (frame_no >= 0) {
            // 有空闲块, 直接调入
            loadPage(page_no, frame_no);
            loaded_page_ = page_no;

            char buf[128];
            snprintf(buf, sizeof(buf),
                     "[缺页] 指令 %d (页%d) → 调入块%d",
                     addr, page_no, frame_no);
            setEvent(buf, -1, page_no, true);
            result = 1;  // 缺页调入
        } else {
            // 无空闲块, 需要置换
            int victim = (algo_ == PageAlgorithm::FIFO)
                         ? findFIFOVictim() : findLRUVictim();

            int old_page = frames_[victim].page_no;

            evictPage(victim);
            loadPage(page_no, victim);
            loaded_page_ = page_no;

            char buf[256];
            snprintf(buf, sizeof(buf),
                     "[缺页置换] 指令 %d (页%d) → 换出页%d (块%d), 调入页%d",
                     addr, page_no, old_page, victim, page_no);
            setEvent(buf, old_page, page_no, true);
            result = 2;  // 缺页置换
        }
    }

    // 标记该地址已执行
    executed_addrs_[addr] = true;

    seq_index_++;

    if (seq_index_ >= (int)sequence_.size()) {
        finished_ = true;
        running_ = false;
        double rate = (step_count_ > 0)
                      ? 100.0 * page_faults_ / step_count_ : 0.0;
        printf("[Paging] 全部 %d 条指令执行完毕, 缺页率: %.1f%%\n",
               step_count_, rate);
    }

    return result;
}

// ========== 状态查询 ==========

bool PagingManager::isFinished() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return finished_;
}

int PagingManager::currentStep() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return step_count_;
}

double PagingManager::faultRate() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (step_count_ <= 0) return 0.0;
    return 100.0 * page_faults_ / step_count_;
}

int PagingManager::pageFaults() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return page_faults_;
}

int PagingManager::totalAccesses() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return step_count_;
}

PagingState PagingManager::getState() const
{
    std::lock_guard<std::mutex> lock(mutex_);

    PagingState state;
    state.algorithm = algo_;
    state.total_instructions = PAGING_TOTAL_INSTRUCTIONS;
    state.total_pages = PAGING_TOTAL_PAGES;
    state.frame_count = PAGING_FRAME_COUNT;

    // 内存块
    for (int i = 0; i < PAGING_FRAME_COUNT; i++) {
        state.frames.push_back(frames_[i]);
    }

    // 页表
    state.page_table = page_table_;

    // 当前指令
    if (seq_index_ < (int)sequence_.size()) {
        int addr = sequence_[seq_index_ > 0 ? seq_index_ - 1 : 0];
        // 显示上一条已执行的指令作为 current
        if (seq_index_ > 0) {
            addr = sequence_[seq_index_ - 1];
        }
        int pn = addr / PAGING_INSTRUCTIONS_PER_PAGE;
        state.current_instruction.addr = addr;
        state.current_instruction.page_no = pn;
        state.current_instruction.offset = addr % PAGING_INSTRUCTIONS_PER_PAGE;
        state.current_instruction.is_current = true;

        if (page_table_[pn].valid) {
            state.current_instruction.physical_addr =
                page_table_[pn].frame_no * PAGING_INSTRUCTIONS_PER_PAGE
                + state.current_instruction.offset;
        } else {
            state.current_instruction.physical_addr = -1;
        }
    } else {
        state.current_instruction.addr = -1;
        state.current_instruction.physical_addr = -1;
        state.current_instruction.is_current = false;
    }

    state.current_step = step_count_;
    state.total_accesses = step_count_;
    state.page_faults = page_faults_;
    state.fault_rate = (step_count_ > 0) ? 100.0 * page_faults_ / step_count_ : 0.0;

    state.instruction_sequence = sequence_;
    state.seq_index = seq_index_;
    state.running = running_;
    state.finished = finished_;

    state.evicted_page = evicted_page_;
    state.loaded_page = loaded_page_;
    state.had_page_fault = had_page_fault_;
    state.last_event = last_event_;
    state.executed_addrs = executed_addrs_;

    return state;
}
