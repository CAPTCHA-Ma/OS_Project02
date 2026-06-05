#include "algorithms.h"
#include "free_chain.h"
#include <cstdio>

// ============================================================
// 首次适应算法 (First Fit)
// ============================================================

bool firstFit(FreePartitionChain& chain, Process& process)
{
    if (process.memory_needed <= 0) {
        fprintf(stderr, "[FF] 进程 P%d 请求内存大小无效: %d KB\n",
                process.pid, process.memory_needed);
        process.status = ProcessStatus::FAILED;
        return false;
    }

    AllocatedBlock result;
    bool success = chain.allocate(process.memory_needed, result, false);

    if (success) {
        process.allocated_addr = result.start_addr;
        process.status = ProcessStatus::RUNNING;
        printf("[FF] 进程 P%d 分配成功: 地址 %d KB, 大小 %d KB\n",
               process.pid, result.start_addr, result.size);
    } else {
        process.allocated_addr = -1;
        process.status = ProcessStatus::FAILED;
        printf("[FF] 进程 P%d 分配失败: 需要 %d KB, 无足够连续空闲内存\n",
               process.pid, process.memory_needed);
    }

    return success;
}


// ============================================================
// 最佳适应算法 (Best Fit)
// ============================================================

bool bestFit(FreePartitionChain& chain, Process& process)
{
    if (process.memory_needed <= 0) {
        fprintf(stderr, "[BF] 进程 P%d 请求内存大小无效: %d KB\n",
                process.pid, process.memory_needed);
        process.status = ProcessStatus::FAILED;
        return false;
    }

    AllocatedBlock result;
    bool success = chain.allocate(process.memory_needed, result, true);

    if (success) {
        process.allocated_addr = result.start_addr;
        process.status = ProcessStatus::RUNNING;
        printf("[BF] 进程 P%d 分配成功: 地址 %d KB, 大小 %d KB\n",
               process.pid, result.start_addr, result.size);
    } else {
        process.allocated_addr = -1;
        process.status = ProcessStatus::FAILED;
        printf("[BF] 进程 P%d 分配失败: 需要 %d KB, 无足够连续空闲内存\n",
               process.pid, process.memory_needed);
    }

    return success;
}
