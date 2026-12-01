#include "ohm/Convolver.h"

#include <algorithm>

namespace ohm {

void Convolver::Stage::prepare(const std::vector<float>& ir, size_t from, size_t to, int blockSize)
{
    block = blockSize;
    const size_t b = static_cast<size_t>(block), n = 2 * b;
    h.clear();
    for (size_t at = from; at < to; at += b) {
        std::vector<Cx> spec(n, Cx(0));
        for (size_t i = 0; i < b && at + i < to; ++i) spec[i] = ir[at + i];
        fft(spec, false);
        h.push_back(std::move(spec));
    }
    fdl.assign(h.size(), std::vector<Cx>(n, Cx(0)));
    prev.assign(b, 0.0f);
    cur.assign(b, 0.0f);
    work.assign(n, Cx(0));
    acc.assign(n, Cx(0));
    head = 0;
}

void Convolver::Stage::reset()
{
    for (auto& f : fdl) std::fill(f.begin(), f.end(), Cx(0));
    std::fill(prev.begin(), prev.end(), 0.0f);
    std::fill(cur.begin(), cur.end(), 0.0f);
    head = 0;
}

void Convolver::Stage::run(std::vector<float>& outBlock)
{
    const size_t b = static_cast<size_t>(block), n = 2 * b, parts = h.size();
    if (parts == 0) { std::fill(outBlock.begin(), outBlock.end(), 0.0f); return; }
    // Overlap-save: the spectrum of the last two input blocks.
    for (size_t i = 0; i < b; ++i) { work[i] = prev[i]; work[b + i] = cur[i]; }
    fft(work, false);
    head = (head + static_cast<int>(parts) - 1) % static_cast<int>(parts);
    fdl[static_cast<size_t>(head)] = work;
    std::fill(acc.begin(), acc.end(), Cx(0));
    for (size_t p = 0; p < parts; ++p) {
        const auto& x = fdl[(static_cast<size_t>(head) + p) % parts];
        const auto& hp = h[p];
        for (size_t k = 0; k < n; ++k) acc[k] += x[k] * hp[k];
    }
    fft(acc, true);
    const double scale = 1.0 / static_cast<double>(n);
    for (size_t i = 0; i < b; ++i) outBlock[i] = static_cast<float>(acc[b + i].real() * scale);
    prev.swap(cur);
}

void Convolver::prepare(const std::vector<float>& ir)
{
    const size_t len = ir.size();
    const size_t headLen = std::min<size_t>(len, kHeadLength);
    headStage_.prepare(ir, 0, headLen, kHead);
    hasTail_ = len > static_cast<size_t>(kHeadLength);
    if (hasTail_) tailStage_.prepare(ir, kHeadLength, len, kTailBlock);
    else tailStage_.h.clear();
    headOut_.assign(kHead, 0.0f);
    tailOut_.assign(kTailBlock, 0.0f);
    ring_.assign(8192, 0.0f);
    pos_ = tailPos_ = 0;
    time_ = 0;
}

void Convolver::reset() noexcept
{
    headStage_.reset();
    if (hasTail_) tailStage_.reset();
    std::fill(headOut_.begin(), headOut_.end(), 0.0f);
    std::fill(ring_.begin(), ring_.end(), 0.0f);
    pos_ = tailPos_ = 0;
    time_ = 0;
}

void Convolver::process(const float* in, float* out, int n) noexcept
{
    if (headStage_.h.empty()) { std::fill(out, out + n, 0.0f); return; }
    const size_t mask = ring_.size() - 1;
    for (int i = 0; i < n; ++i) {
        const float x = in[i];
        headStage_.cur[static_cast<size_t>(pos_)] = x;
        float y = headOut_[static_cast<size_t>(pos_)];
        float& r = ring_[time_ & mask];
        y += r;
        r = 0.0f;
        out[i] = y;
        if (++pos_ == kHead) { headStage_.run(headOut_); pos_ = 0; }
        if (hasTail_) {
            tailStage_.cur[static_cast<size_t>(tailPos_)] = x;
            if (++tailPos_ == kTailBlock) {
                // The block that just ended started at time_ + 1 - kTailBlock; its tail sounds
                // kHeadLength later, plus the head's latency.
                tailStage_.run(tailOut_);
                const size_t start = time_ + 1 - kTailBlock + kHeadLength + kHead;
                for (size_t k = 0; k < static_cast<size_t>(kTailBlock); ++k) ring_[(start + k) & mask] += tailOut_[k];
                tailPos_ = 0;
            }
        }
        ++time_;
    }
}

} // namespace ohm
