#pragma once
// Low-latency convolution for impulse responses (cabinets, rooms): a uniform
// partitioned head (64-sample blocks, the only latency) and a tail in
// 1024-sample partitions that is computed ahead of time. prepare() allocates
// (UI thread); process() is real-time safe.

#include "ohm/Fft.h"

#include <vector>

namespace ohm {

class Convolver {
public:
    static constexpr int kHead = 64;         // block size and latency of the head, in samples
    static constexpr int kTailBlock = 1024;
    static constexpr int kHeadLength = 2048; // the part of the IR the head covers

    void prepare(const std::vector<float>& ir);
    void reset() noexcept;
    void process(const float* in, float* out, int n) noexcept;
    bool empty() const noexcept { return headStage_.h.empty(); }
    static constexpr int latency() noexcept { return kHead; }

private:
    struct Stage {
        int block = 64;
        std::vector<std::vector<Cx>> h;   // IR partition spectra (size 2*block)
        std::vector<std::vector<Cx>> fdl; // input spectra, newest first (ring)
        int head = 0;
        std::vector<float> prev, cur;     // previous and current input block
        std::vector<Cx> work, acc;
        void prepare(const std::vector<float>& ir, size_t from, size_t to, int blockSize);
        void reset();
        void run(std::vector<float>& outBlock); // cur is full: convolve, result in outBlock (block samples)
    };
    Stage headStage_, tailStage_;
    bool hasTail_ = false;
    std::vector<float> headOut_, tailOut_, ring_;
    int pos_ = 0, tailPos_ = 0;
    size_t time_ = 0;
};

} // namespace ohm
