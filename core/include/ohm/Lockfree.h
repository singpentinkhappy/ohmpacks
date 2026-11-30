#pragma once
// Lock-free hand-over between the UI thread and the audio thread.
// The audio thread never allocates, frees or waits on anything in here.

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>

namespace ohm {

// Single-producer single-consumer queue with a fixed capacity (power of two).
template <typename T, size_t Capacity>
class SpscQueue {
    static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");
public:
    bool push(const T& v) noexcept
    {
        const size_t w = write_.load(std::memory_order_relaxed);
        if (w - read_.load(std::memory_order_acquire) >= Capacity) return false; // full
        items_[w & (Capacity - 1)] = v;
        write_.store(w + 1, std::memory_order_release);
        return true;
    }
    bool pop(T& out) noexcept
    {
        const size_t r = read_.load(std::memory_order_relaxed);
        if (r == write_.load(std::memory_order_acquire)) return false; // empty
        out = items_[r & (Capacity - 1)];
        read_.store(r + 1, std::memory_order_release);
        return true;
    }
    size_t size() const noexcept { return write_.load(std::memory_order_acquire) - read_.load(std::memory_order_acquire); }
private:
    std::array<T, Capacity> items_{};
    std::atomic<size_t> write_{0}, read_{0};
};

// Single-producer single-consumer ring of samples (for recording: audio
// thread writes, UI thread drains). Capacity is a power of two.
class SampleRing {
public:
    explicit SampleRing(size_t capacityPow2 = size_t{1} << 19) : buf_(new float[capacityPow2]), cap_(capacityPow2) {}
    size_t write(const float* src, size_t n) noexcept
    {
        const size_t w = write_.load(std::memory_order_relaxed);
        const size_t free = cap_ - (w - read_.load(std::memory_order_acquire));
        if (n > free) { dropped_.fetch_add(n - free, std::memory_order_relaxed); n = free; }
        for (size_t i = 0; i < n; ++i) buf_[(w + i) & (cap_ - 1)] = src[i];
        write_.store(w + n, std::memory_order_release);
        return n;
    }
    template <typename Sink> size_t drain(Sink&& sink)
    {
        const size_t r = read_.load(std::memory_order_relaxed);
        const size_t n = write_.load(std::memory_order_acquire) - r;
        for (size_t i = 0; i < n; ++i) sink(buf_[(r + i) & (cap_ - 1)]);
        read_.store(r + n, std::memory_order_release);
        return n;
    }
    size_t dropped() const noexcept { return dropped_.load(std::memory_order_relaxed); }
    void resetDropped() noexcept { dropped_.store(0, std::memory_order_relaxed); }
private:
    std::unique_ptr<float[]> buf_;
    size_t cap_;
    std::atomic<size_t> write_{0}, read_{0}, dropped_{0};
};

// Hands immutable snapshots (the compiled song) to the audio thread.
// UI thread: publish() and collect(). Audio thread: acquire().
// Old snapshots are always deleted on the UI thread.
template <typename T>
class SnapshotExchange {
public:
    ~SnapshotExchange()
    {
        delete pending_.load();
        delete retired_.load();
        delete current_;
    }
    // UI thread.
    void publish(std::unique_ptr<T> next)
    {
        collect();
        delete pending_.exchange(next.release(), std::memory_order_acq_rel); // never seen by audio
    }
    // UI thread: free the snapshot the audio thread has stopped using.
    void collect() { delete retired_.exchange(nullptr, std::memory_order_acq_rel); }

    // Audio thread: returns the newest snapshot (may be null before the first publish).
    const T* acquire() noexcept
    {
        if (retired_.load(std::memory_order_acquire) == nullptr) {
            if (T* p = pending_.exchange(nullptr, std::memory_order_acq_rel)) {
                retired_.store(current_, std::memory_order_release);
                current_ = p;
            }
        }
        return current_;
    }
private:
    std::atomic<T*> pending_{nullptr}, retired_{nullptr};
    T* current_ = nullptr; // owned by the audio thread
};

} // namespace ohm
