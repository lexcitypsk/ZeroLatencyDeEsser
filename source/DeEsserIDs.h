#pragma once

#include <atomic>

#include "pluginterfaces/base/funknown.h"

namespace Steinberg {
namespace Vst {
namespace DeEsser {

//------------------------------------------------------------------------
// Parameter IDs (fourcc, printable ASCII, unique within the plugin)
//------------------------------------------------------------------------
enum
{
    kBypassId = 'byps',
    kFreqId = 'freq',
    kBandId = 'bwth', // bandwidth, expressed as filter Q
    kThreshId = 'thld',
    kRatioId = 'rati',
    kAttackId = 'atkr',
    kReleaseId = 'rlsr',
    kModeId = 'mode', // 0 = full-signal, 1 = parallel (band) reduction
    kMakeupId = 'mkup',
};

//------------------------------------------------------------------------
// FUIDs (one per class, must be unique per plugin)
//------------------------------------------------------------------------
static const FUID kDeEsserProcessorFUID = {0xD1E2A3B4, 0xC5D6E7F8, 0x0A1B2C3D, 0x4E5F6071};
static const FUID kDeEsserControllerFUID = {0xA2B3C4D5, 0xE6F70819, 0x2A3B4C5D, 0x6E7F8091};

//------------------------------------------------------------------------
// Parameter ranges / defaults (shared by controller and processor)
//------------------------------------------------------------------------
// Frequency of the sibilance detection band, in Hz (linear).
inline constexpr float kFreqMinHz = 2000.0f;
inline constexpr float kFreqMaxHz = 12000.0f;
inline constexpr float kFreqDefaultHz = 5000.0f;

// Detection-band width as filter Q. 1.0 ~ 1 octave, higher = narrower.
inline constexpr float kBandMinQ = 0.5f;
inline constexpr float kBandMaxQ = 8.0f;
inline constexpr float kBandDefaultQ = 1.41f;

// Threshold in dBFS at which the detection band starts being reduced.
inline constexpr float kThreshMinDb = -60.0f;
inline constexpr float kThreshMaxDb = 0.0f;
inline constexpr float kThreshDefaultDb = -12.0f;

inline constexpr float kRatioMin = 1.0f;
inline constexpr float kRatioMax = 10.0f;
inline constexpr float kRatioDefault = 4.0f;

inline constexpr float kAttackMinMs = 0.1f;
inline constexpr float kAttackMaxMs = 100.0f;
inline constexpr float kAttackDefaultMs = 5.0f;

inline constexpr float kReleaseMinMs = 10.0f;
inline constexpr float kReleaseMaxMs = 500.0f;
inline constexpr float kReleaseDefaultMs = 80.0f;

inline constexpr float kMakeupMaxDb = 12.0f;
inline constexpr float kMakeupDefaultDb = 0.0f;

// Hard clamp for the gain reduction so the de-esser never fully mutes.
inline constexpr float kMaxGrDb = 30.0f;

// Fixed RMS window for the level detector (transient-sensitive, musical).
inline constexpr float kRmsWindowMs = 5.0f;

//------------------------------------------------------------------------
// GR meter shared between the audio thread (processor) and the UI thread
// (view). The value is the current gain reduction in dB (<= 0).
//------------------------------------------------------------------------
inline std::atomic<float>& grMeterDb()
{
    static std::atomic<float> value{0.0f};
    return value;
}

} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
