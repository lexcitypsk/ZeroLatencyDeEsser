#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "pluginterfaces/base/funknown.h"

namespace Steinberg {
namespace Vst {
namespace DeEsser {

//------------------------------------------------------------------------
// Real-time-safe audio tap for the editor's spectrum analyzer.
//
// One tap lives in the edit controller. The processor binds to it through
// IAnalyzerPeer (queried over the VST3/AU IConnectionPoint peer link) and
// pushes one {input, output} mono frame per processed sample. The editor
// drains frames at its own refresh rate and runs the FFT on the UI thread,
// so the audio path only pays two float stores per sample and never blocks,
// allocates or waits. Consequently the analyzer may lag the audio (its FFT
// window is buffered), while audio processing itself stays zero-latency.
//
// Single-producer / single-consumer ring buffer: the audio thread is the
// only writer of frame data and the UI thread is the only reader. The
// monotonic counters are atomic and unread slots are never overwritten.
//------------------------------------------------------------------------
class AnalyzerTap
{
public:
    static constexpr uint32_t kCapacity = 16384; // frames, power of two
    static constexpr uint32_t kCapacityMask = kCapacity - 1;

    struct Frame
    {
        float in;
        float out;
    };

    AnalyzerTap() = default;

    // Audio thread: clear the stream and ask the editor to reset its display.
    void resetStream()
    {
        writePos_.store(0, std::memory_order_release);
        readPos_.store(0, std::memory_order_release);
        writePosLocal_ = 0;
        freeFrames_ = kCapacity;
        clearRequested_.store(true, std::memory_order_release);
    }

    void setSampleRate(float sampleRate)
    {
        if (sampleRate > 0.0f)
            sampleRate_.store(sampleRate, std::memory_order_relaxed);
    }

    float sampleRate() const
    {
        return sampleRate_.load(std::memory_order_relaxed);
    }

    // --- audio thread ----------------------------------------------------
    void beginBlock()
    {
        writePosLocal_ = writePos_.load(std::memory_order_relaxed);
        const uint64_t read = readPos_.load(std::memory_order_acquire);
        const uint64_t used = writePosLocal_ - read;
        freeFrames_ = (used >= kCapacity) ? 0u : static_cast<uint32_t>(kCapacity - used);
    }

    inline void push(float in, float out)
    {
        if (freeFrames_ == 0)
            return; // editor is not draining; drop instead of blocking audio
        frames_[writePosLocal_ & kCapacityMask] = {in, out};
        ++writePosLocal_;
        --freeFrames_;
    }

    void endBlock()
    {
        writePos_.store(writePosLocal_, std::memory_order_release);
    }

    // --- editor / UI thread ----------------------------------------------
    // Copies up to maxFrames unread frames (oldest first) into `out` and
    // marks them consumed. Returns the number of frames copied.
    uint32_t read(Frame* out, uint32_t maxFrames)
    {
        if (!out || maxFrames == 0)
            return 0;

        uint64_t start = readPos_.load(std::memory_order_relaxed);
        const uint64_t write = writePos_.load(std::memory_order_acquire);
        if (write <= start)
            return 0;

        // The producer never overwrites unread frames; if the stream was
        // reset concurrently, keep only the newest frames still intact.
        if (write - start > kCapacity)
            start = write - kCapacity;

        uint32_t count = static_cast<uint32_t>(write - start);
        if (count > maxFrames)
            count = maxFrames;
        for (uint32_t i = 0; i < count; ++i)
            out[i] = frames_[(start + i) & kCapacityMask];
        readPos_.store(start + count, std::memory_order_release);
        return count;
    }

    // Returns true once after resetStream() so the editor can clear history.
    bool takeClearRequest()
    {
        return clearRequested_.exchange(false, std::memory_order_acq_rel);
    }

private:
    std::array<Frame, kCapacity> frames_{};
    std::atomic<uint64_t> writePos_{0};
    std::atomic<uint64_t> readPos_{0};
    std::atomic<float> sampleRate_{48000.0f};
    std::atomic<bool> clearRequested_{false};

    // Owned exclusively by the audio thread between beginBlock/endBlock.
    uint64_t writePosLocal_ = 0;
    uint32_t freeFrames_ = kCapacity;
};

//------------------------------------------------------------------------
// Private peer interface implemented by the edit controller so the
// processor can find the controller's AnalyzerTap over IConnectionPoint
// without depending on the concrete controller class.
//
// It is deliberately not an FUnknown: the object is still reference-counted
// through its normal FUnknown entry points, but queryInterface() returns
// this small side interface for kAnalyzerPeerIID and releasePeer() drops
// the reference taken there. This avoids a second FUnknown base in the
// controller (which would make addRef/release ambiguous).
//------------------------------------------------------------------------
struct IAnalyzerPeer
{
    virtual ~IAnalyzerPeer() = default;
    virtual AnalyzerTap* PLUGIN_API getAnalyzerTap() = 0;
    virtual void PLUGIN_API releasePeer() = 0;
};

static const ::Steinberg::TUID kAnalyzerPeerIID =
    INLINE_UID(0x5A444541, 0x4E4C5A21, 0x7A31C0DE, 0x00000001);

} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
