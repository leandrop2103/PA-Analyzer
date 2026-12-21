#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace pa::core {

/// Lock-free Triple Buffer for publishing complete snapshots (e.g. SpectrumFrame)
/// from a single producer thread (DSP worker) to a single consumer thread (UI).
/// Storage is allocated once on construction on the heap so large frame types
/// (65-100 KB) never overflow the Win32 thread stack or skip stack guard pages.
/// Neither publish() nor consumeLatest() ever blocks or allocates.
template <typename T>
class TripleBuffer {
public:
    TripleBuffer()
        : buffers_(std::make_unique<std::array<T, 3>>()) {}

    TripleBuffer(const TripleBuffer&) = delete;
    TripleBuffer& operator=(const TripleBuffer&) = delete;

    /// Returns a mutable reference to the producer's private back buffer.
    [[nodiscard]] T& writeBuffer() noexcept { return (*buffers_)[writeIdx_]; }

    /// Publishes the current write buffer as the newest ready frame.
    void publish() noexcept {
        const std::uint8_t nextReady = static_cast<std::uint8_t>(writeIdx_ | kNewFlag);
        const std::uint8_t prev = ready_.exchange(nextReady, std::memory_order_acq_rel);
        writeIdx_ = prev & kIndexMask;
    }

    /// Consumes the latest published frame if available.
    /// Returns true if the read buffer was updated with a new frame.
    bool consumeLatest() noexcept {
        const std::uint8_t current = ready_.load(std::memory_order_relaxed);
        if ((current & kNewFlag) == 0) {
            return false;
        }
        const std::uint8_t nextReady = static_cast<std::uint8_t>(readIdx_);
        const std::uint8_t prev = ready_.exchange(nextReady, std::memory_order_acq_rel);
        readIdx_ = prev & kIndexMask;
        return true;
    }

    /// Returns a const reference to the consumer's currently acquired frame.
    [[nodiscard]] const T& readBuffer() const noexcept { return (*buffers_)[readIdx_]; }

    /// Returns a mutable reference to the consumer's buffer (useful for initial fill).
    [[nodiscard]] T& mutableReadBuffer() noexcept { return (*buffers_)[readIdx_]; }

private:
    static constexpr std::uint8_t kIndexMask = 0x03;
    static constexpr std::uint8_t kNewFlag = 0x04;

    std::unique_ptr<std::array<T, 3>> buffers_;
    std::uint8_t writeIdx_{0};
    alignas(64) std::atomic<std::uint8_t> ready_{1};
    alignas(64) std::uint8_t readIdx_{2};
};

} // namespace pa::core
