#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstring>
#include <vector>

namespace pa::core {

/// Single-Producer Single-Consumer (SPSC) lock-free ring buffer.
/// Pre-allocated on resize/construction; push() and pop() perform zero heap
/// allocations and never block. Capacity is always rounded up to a power of 2.
template <typename T>
class LockFreeRingBuffer {
public:
    explicit LockFreeRingBuffer(std::size_t minCapacity = 131072) {
        reset(minCapacity);
    }

    LockFreeRingBuffer(const LockFreeRingBuffer&) = delete;
    LockFreeRingBuffer& operator=(const LockFreeRingBuffer&) = delete;

    /// Re-allocates storage and resets indices. Must be called only when both
    /// producer and consumer are stopped.
    void reset(std::size_t minCapacity) {
        const std::size_t cap = std::bit_ceil(std::max<std::size_t>(minCapacity, 16));
        buffer_.assign(cap, T{});
        capacity_ = cap;
        mask_ = cap - 1;
        writeIndex_.store(0, std::memory_order_relaxed);
        readIndex_.store(0, std::memory_order_relaxed);
    }

    /// Clears indices without reallocating. Safe when consumer/producer idle.
    void clear() noexcept {
        writeIndex_.store(0, std::memory_order_relaxed);
        readIndex_.store(0, std::memory_order_relaxed);
    }

    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

    [[nodiscard]] std::size_t availableRead() const noexcept {
        const std::size_t w = writeIndex_.load(std::memory_order_acquire);
        const std::size_t r = readIndex_.load(std::memory_order_relaxed);
        return w - r;
    }

    [[nodiscard]] std::size_t availableWrite() const noexcept {
        const std::size_t w = writeIndex_.load(std::memory_order_relaxed);
        const std::size_t r = readIndex_.load(std::memory_order_acquire);
        return capacity_ - (w - r);
    }

    /// Writes up to `count` items. Returns number of items actually written.
    std::size_t push(const T* data, std::size_t count) noexcept {
        const std::size_t w = writeIndex_.load(std::memory_order_relaxed);
        const std::size_t r = readIndex_.load(std::memory_order_acquire);
        const std::size_t freeSpace = capacity_ - (w - r);
        const std::size_t toWrite = std::min(count, freeSpace);
        if (toWrite == 0) {
            return 0;
        }

        const std::size_t start = w & mask_;
        const std::size_t firstPart = std::min(toWrite, capacity_ - start);
        std::memcpy(buffer_.data() + start, data, firstPart * sizeof(T));
        const std::size_t secondPart = toWrite - firstPart;
        if (secondPart > 0) {
            std::memcpy(buffer_.data(), data + firstPart, secondPart * sizeof(T));
        }

        writeIndex_.store(w + toWrite, std::memory_order_release);
        return toWrite;
    }

    /// Reads up to `count` items into `out`. Returns number of items actually read.
    std::size_t pop(T* out, std::size_t count) noexcept {
        const std::size_t r = readIndex_.load(std::memory_order_relaxed);
        const std::size_t w = writeIndex_.load(std::memory_order_acquire);
        const std::size_t avail = w - r;
        const std::size_t toRead = std::min(count, avail);
        if (toRead == 0) {
            return 0;
        }

        const std::size_t start = r & mask_;
        const std::size_t firstPart = std::min(toRead, capacity_ - start);
        std::memcpy(out, buffer_.data() + start, firstPart * sizeof(T));
        const std::size_t secondPart = toRead - firstPart;
        if (secondPart > 0) {
            std::memcpy(out + firstPart, buffer_.data(), secondPart * sizeof(T));
        }

        readIndex_.store(r + toRead, std::memory_order_release);
        return toRead;
    }

    /// Discards up to `count` items without copying.
    std::size_t discard(std::size_t count) noexcept {
        const std::size_t r = readIndex_.load(std::memory_order_relaxed);
        const std::size_t w = writeIndex_.load(std::memory_order_acquire);
        const std::size_t toDiscard = std::min(count, w - r);
        readIndex_.store(r + toDiscard, std::memory_order_release);
        return toDiscard;
    }

private:
    std::vector<T> buffer_;
    std::size_t capacity_{0};
    std::size_t mask_{0};

    alignas(64) std::atomic<std::size_t> writeIndex_{0};
    alignas(64) std::atomic<std::size_t> readIndex_{0};
};

} // namespace pa::core
