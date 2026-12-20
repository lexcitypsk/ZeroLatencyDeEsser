#pragma once

#include <atomic>
#include <cmath>

#include "public.sdk/source/vst/vstaudioeffect.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "DeEsserIDs.h"

namespace Steinberg {
namespace Vst {
namespace DeEsser {

class AnalyzerTap;

//------------------------------------------------------------------------
// DeEsserProcessor - zero-latency, feed-forward, frequency-based de-esser.
//
// Architecture (no look-ahead, no buffer, no delay -> host latency = 0):
//
//   sidechain = 0.5*(L+R)            // stereo-linked detection
//   band       = biquad-BP(sidechain) // isolates the sibilance frequency
//   level      = RMS(band)           // fast, transient-sensitive
//   excess     = level - threshold
//   targetGR   = excess>0 ? excess*(1 - 1/ratio) : 0   (feed-forward)
//   GR         = envelope(targetGR, attack, release)   // causal, per sample
//   gain       = 10^(-GR/20)
//
//   Full mode    : out = in * gain
//   Parallel mode: out = (in - band) + band*gain   // only the sibilant band
//
// Because every stage is causal (IIR filters + exponential envelopes on the
// current sample), output[n] never depends on input[n+1]. The plugin reports
// getLatencySamples() == 0 and getTailSamples() == kNoTail.
//------------------------------------------------------------------------
class DeEsserProcessor : public AudioEffect
{
public:
    DeEsserProcessor();
    ~DeEsserProcessor() override;

    tresult PLUGIN_API initialize(FUnknown* context) override;
    tresult PLUGIN_API terminate() override;

    tresult PLUGIN_API process(ProcessData& data) override;
    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override;
    tresult PLUGIN_API setProcessing(TBool state) override;
    tresult PLUGIN_API setActive(TBool state) override;

    // Peer link (host/AU wrapper): bind/unbind the editor's analyzer tap so
    // process() can feed the spectrum display without touching latency.
    tresult PLUGIN_API connect(IConnectionPoint* other) override;
    tresult PLUGIN_API disconnect(IConnectionPoint* other) override;

    tresult PLUGIN_API setState(IBStream* state) override;
    tresult PLUGIN_API getState(IBStream* state) override;

    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                          SpeakerArrangement* outputs, int32 numOuts) override;

    // Zero latency and no tail.
    uint32 PLUGIN_API getLatencySamples() override { return 0; }
    uint32 PLUGIN_API getTailSamples() override { return kNoTail; }

    // Host-less parameter control (used by the standalone tool and the tests):
    // sets a parameter by its normalized value and refreshes coefficients.
    void setParam(ParamID id, float normalized);

private:
    void resetState();
    void updateCoefficients();

    // ---- parameters (normalized 0..1, as delivered by the host) ----------
    // Defaults are the normalized equivalents of the "default" real values
    // (see DeEsserIDs.h) so a host-less run behaves like the documented preset.
    float valueBypass = 0.0f;
    float valueFreq = 0.3f;      // 5000 Hz
    float valueBand = 0.121333f; // Q 1.41
    float valueThresh = 0.8f;    // -12 dB
    float valueRatio = 0.33333f; // 4:1
    float valueAttack = 0.049049f; // 5 ms
    float valueRelease = 0.142857f; // 80 ms
    float valueMode = 1.0f; // default: parallel
    float valueMakeup = 0.0f;

    bool bypass = false;
    bool parallel = true;

    // ---- derived, linear/dB values --------------------------------------
    float threshDb = kThreshDefaultDb;
    float ratio = kRatioDefault;
    float attackCoeff = 0.0f;
    float releaseCoeff = 0.0f;
    float rmsCoeff = 0.0f;
    float makeupLin = 1.0f;
    float makeupSmooth = 1.0f;
    float makeupCoeff = 0.0f;

    // ---- filter + envelope state ----------------------------------------
    struct BiquadBP
    {
        float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        float x1 = 0, x2 = 0, y1 = 0, y2 = 0;

        // RBJ band-pass, 0 dB constant peak gain.
        void set(float f0, float q, float fs)
        {
            // Literal pi: MSVC does not define M_PI without _USE_MATH_DEFINES.
            const double w0 = 2.0 * 3.14159265358979323846 * f0 / fs;
            const double cosw0 = std::cos(w0);
            const double alpha = std::sin(w0) / (2.0 * q);
            const double a0 = 1.0 + alpha;
            b0 = (float)(alpha / a0);
            b1 = 0.0f;
            b2 = (float)(-alpha / a0);
            a1 = (float)(-2.0 * cosw0 / a0);
            a2 = (float)((1.0 - alpha) / a0);
        }
        float process(float x)
        {
            const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }
        void reset() { x1 = x2 = y1 = y2 = 0; }
    };

    BiquadBP bpL, bpR; // per-channel band-passes
    float rms2 = 0.0f; // decaying sum of squares of the detection band
    float grDb = 0.0f; // current gain reduction (<= 0 dB), causal envelope

    float meterDb = 0.0f; // display-only, smoothed

    // Editor analyzer tap (lives in the edit controller; null when headless).
    std::atomic<AnalyzerTap*> analyzerTap_{nullptr};
};

} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
