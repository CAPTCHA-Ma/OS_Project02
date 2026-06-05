#pragma once

#include "types.h"
#include <vector>
#include <random>

/**
 * @brief 自动演示进程生成器
 *
 * 生成一个合理的随机请求序列，确保:
 *   - 进程到达间隔适中 (AUTO_ARRIVAL_MIN ~ AUTO_ARRIVAL_MAX 秒)
 *   - 运行时间适中 (AUTO_RUNTIME_MIN ~ AUTO_RUNTIME_MAX 秒)
 *   - 内存需求合理 (AUTO_MEM_MIN ~ AUTO_MEM_MAX KB)
 *   - 不会出现某个进程长期不回收的问题
 *
 * 生成策略:
 *   1. 累计到达时间递增，确保进程不会扎堆
 *   2. 内存需求随机但有上限，确保多数进程能分配成功
 *   3. 运行时长随机，但控制范围使回收节奏合理
 *   4. 总内存 640K，单进程最多 200K，保证至少能同时运行 3 个进程
 */
class ProcessGenerator {
public:
    ProcessGenerator();

    /**
     * @brief 生成一批进程用于自动演示
     * @param count           生成的进程数量
     * @param total_memory    系统总内存 (用于约束内存需求)
     * @return 进程列表 (按到达时间排序)
     */
    std::vector<Process> generate(int count, int total_memory = TOTAL_MEMORY_SIZE);

    /// 设置随机种子 (用于可重现的测试)
    void setSeed(unsigned int seed);

private:
    std::mt19937 rng_;

    /// 生成 [min, max] 范围内的随机整数
    int randInt(int min, int max);
};
