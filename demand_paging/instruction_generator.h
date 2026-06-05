#pragma once

#include "types.h"
#include <vector>
#include <random>

/**
 * @brief 请求调页指令序列生成器
 *
 * 按照 PPT 规定的模式生成 320 条不重复的指令序列:
 *   - 50% 顺序执行 (m+1)
 *   - 25% 向前跳转 (跳转到 [0, m-1] 中的一条未执行指令)
 *   - 25% 向后跳转 (跳转到 [m1+2, 319] 中的一条未执行指令)
 *
 * 算法:
 *   1. 随机选取起始指令 m
 *   2. 执行 m+1 (顺序)
 *   3. 跳转到 m1 ∈ [0, m-1] (向前)
 *   4. 执行 m1+1 (顺序)
 *   5. 跳转到 m2 ∈ [m1+2, 319] (向后)
 *   6. 执行 m2+1 (顺序)
 *   7. 令 m = m2, 重复 3~7, 直到生成 320 条指令
 *
 * 每条指令在序列中仅出现一次。
 */
class InstructionGenerator {
public:
    InstructionGenerator();

    /**
     * @brief 生成 320 条指令序列
     * @return 指令地址序列 (值域 0~319, 无重复)
     *
     * 如果正常算法无法填满 320 条 (边界情况),
     * 剩余位置用未执行的指令按地址顺序补齐。
     */
    std::vector<int> generate();

    /// 设置随机种子
    void setSeed(unsigned int seed);

    /// 获取生成统计信息
    int sequentialCount()  const { return stat_sequential_; }
    int forwardJumpCount() const { return stat_forward_; }
    int backwardJumpCount()const { return stat_backward_; }

private:
    std::mt19937 rng_;
    int stat_sequential_ = 0;
    int stat_forward_ = 0;
    int stat_backward_ = 0;

    int randInt(int min, int max);
    void resetStats();
};
