#pragma once

#include "types.h"

// 前向声明
class FreePartitionChain;

/**
 * @brief 首次适应算法 (First Fit)
 *
 * 从空闲分区链的头部开始顺序查找，选择第一个大小 >= 需求的空闲块进行分配。
 * 若找到的空闲块大于需求，则从低地址端切割，剩余部分留在链中。
 *
 * @param chain        空闲分区链
 * @param process      申请内存的进程 (会修改 allocated_addr 和 status)
 * @return true=分配成功, false=无足够连续内存
 */
bool firstFit(FreePartitionChain& chain, Process& process);

/**
 * @brief 最佳适应算法 (Best Fit)
 *
 * 遍历整个空闲分区链，选择大小 >= 需求且大小最小的空闲块进行分配。
 * 目的是保留较大的空闲块给后续大需求进程，减少外部碎片。
 * 若找到的空闲块大于需求，则从低地址端切割，剩余部分留在链中。
 *
 * @param chain        空闲分区链
 * @param process      申请内存的进程 (会修改 allocated_addr 和 status)
 * @return true=分配成功, false=无足够连续内存
 */
bool bestFit(FreePartitionChain& chain, Process& process);
