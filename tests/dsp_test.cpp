// Standalone DSP regression test for the zero-latency de-esser core (no host).
#include "DeEsserProcessor.h"
#include "DeEsserIDs.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace Steinberg::Vst::DeEsser;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int32 kBlockSize = 512;
constexpr double kPi = 3.14159265358979323846;

int gFailures = 0;

void check(bool condition, const char* what)
{
    std::printf("%s: %s\n", condition ? "PASS" : "FAIL", what);
    if (!condition)
        ++gFailures;
}

void processBlock(DeEsserProcessor& proc, const std::vector<float>& inL, const std::vector<float>& inR,
                  std::vector<float>& outL, std::vector<float>& outR)
{
    outL.assign(inL.size(), 0.0f);
    outR.assign(inR.size(), 0.0f);

    float* inChannels[2] = {const_cast<float*>(inL.data()), const_cast<float*>(inR.data())};
    float* outChannels[2] = {outL.data(), outR.data()};

    AudioBusBuffers input{};
    input.numChannels = 2;
    input.channelBuffers32 = inChannels;

    AudioBusBuffers output{};
    output.numChannels = 2;
    output.channelBuffers32 = outChannels;

    ProcessData data{};
    data.numSamples = (int32)inL.size();
    data.numInputs = 1;
    data.numOutputs = 1;
    data.inputs = &input;
    data.outputs = &output;

    proc.process(data);
}

// Fill L and R with a sine of the given amplitude/frequency.
void fillTone(std::vector<float>& buf, double freq, double amp, int32 n)
{
    for (int32 i = 0; i < n; ++i)
        buf[i] = (float)(amp * std::sin(2.0 * kPi * freq * i / kSampleRate));
}

// Estimate the amplitude of a pure tone inside [start, start+n) of buf, using
// in-phase/quadrature correlation. Returns 0 if the buffer is empty.
double amplitudeAt(const std::vector<float>& buf, int32 start, int32 n, double freq)
{
    if (n <= 0)
        return 0.0;
    double sumS = 0.0, sumC = 0.0;
    for (int32 i = 0; i < n; ++i)
    {
        const double phase = 2.0 * kPi * freq * (start + i) / kSampleRate;
        sumS += buf[start + i] * std::sin(phase);
        sumC += buf[start + i] * std::cos(phase);
    }
    const double amp = 2.0 / n * std::sqrt(sumS * sumS + sumC * sumC);
    return amp;
}

void setupProc(DeEsserProcessor& proc)
{
    proc.setActive(false);
    proc.setActive(true);
}

} // namespace

int main()
{
    DeEsserProcessor proc;
    proc.initialize(nullptr);

    ProcessSetup setup{};
    setup.processMode = kRealtime;
    setup.symbolicSampleSize = kSample32;
    setup.maxSamplesPerBlock = kBlockSize;
    setup.sampleRate = kSampleRate;
    proc.setupProcessing(setup);
    proc.setProcessing(true);

    std::printf("=== Zero-Latency De-Esser DSP tests ===\n");

    // --- 1. latency / tail ------------------------------------------------
    check(proc.getLatencySamples() == 0, "getLatencySamples() == 0");
    check(proc.getTailSamples() == kNoTail, "getTailSamples() == kNoTail");

    // --- 2. zero-latency: response starts on sample 0, no delayed tail -----
    {
        setupProc(proc);
        std::vector<float> inL(kBlockSize, 0.0f), inR(kBlockSize, 0.0f);
        std::vector<float> outL, outR;
        inL[0] = 1.0f;
        inR[0] = 1.0f;
        processBlock(proc, inL, inR, outL, outR);

        // No reduction (impulse RMS tiny) -> parallel mode is perfectly
        // transparent: out == in. Response at sample 0, no delayed impulse.
        check(std::fabs(outL[0] - inL[0]) < 1.0e-3f, "response starts on sample 0 (no look-ahead delay)");
        check(std::fabs(outL[1]) < 1.0e-4f, "no delayed impulse energy in the tail");

        // out must equal in everywhere when there is no reduction.
        float maxErr = 0.0f;
        for (int32 i = 0; i < kBlockSize; ++i)
            maxErr = std::max(maxErr, std::fabs(outL[i] - inL[i]));
        check(maxErr < 1.0e-3f, "perfectly transparent when below threshold (zero-latency, no buffering)");
    }

    // --- 3. frequency selectivity: in-band sibilant is reduced ------------
    {
        setupProc(proc);
        const int32 n = 48000; // 1 second
        std::vector<float> inL(n), inR(n);
        fillTone(inL, 5000.0, std::pow(10.0, 6.0 / 20.0), n); // +6 dBFS
        inR = inL;
        std::vector<float> outL, outR;
        processBlock(proc, inL, inR, outL, outR);

        const double inAmp = std::pow(10.0, 6.0 / 20.0);
        const double outAmp = amplitudeAt(outL, n / 2, n / 2, 5000.0);
        const float gr = grMeterDb().load(std::memory_order_relaxed);

        check(outAmp < inAmp * 0.7, "5 kHz (in-band) is attenuated");
        check(outAmp > inAmp * 0.15, "5 kHz is not over-attenuated");
        check(gr < -5.0f && gr >= -18.0f, "GR meter shows real gain reduction");
        std::printf("      5 kHz in %.3f -> out %.3f, GR %.2f dB\n", inAmp, outAmp, gr);
    }

    // --- 4. out-of-band transparency: 200 Hz passes untouched --------------
    {
        setupProc(proc);
        const int32 n = 48000;
        // Keep the out-of-band tone well below 0 dBFS so the safety clip does
        // not distort the comparison.
        const double aOut = std::pow(10.0, -6.0 / 20.0); // -6 dBFS
        std::vector<float> inL(n), inR(n);
        fillTone(inL, 200.0, aOut, n);
        inR = inL;
        std::vector<float> outL, outR;
        processBlock(proc, inL, inR, outL, outR);

        const double outAmp = amplitudeAt(outL, n / 2, n / 2, 200.0);
        const float gr = grMeterDb().load(std::memory_order_relaxed);

        float maxErr = 0.0f;
        for (int32 i = 0; i < n; ++i)
            maxErr = std::max(maxErr, std::fabs(outL[i] - inL[i]));
        check(maxErr < 1.0e-4f, "200 Hz (out-of-band) is bit-transparent in parallel mode");

        // Full-mode probe: out = in * g, so out/in reveals the gain g for 200 Hz.
        {
            DeEsserProcessor pf;
            pf.initialize(nullptr);
            pf.setupProcessing(setup);
            pf.setActive(true);
            pf.setProcessing(true);
            pf.setParam(kModeId, 0.0f); // full
            std::vector<float> outLf, outRf;
            processBlock(pf, inL, inR, outLf, outRf);
            const double g200 = amplitudeAt(outLf, n / 2, n / 2, 200.0) / aOut;
            check(std::fabs(g200 - 1.0) < 0.02, "full mode: 200 Hz untouched when no sibilance");
        }
        check(std::fabs(outAmp - aOut) / aOut < 0.02, "200 Hz (out-of-band) is not touched");
        check(gr > -0.5f, "no gain reduction for out-of-band content");
        std::printf("      200 Hz in %.3f -> out %.3f, GR %.2f dB\n", aOut, outAmp, gr);
    }

    // --- 5. parallel mode preserves non-sibilant content ------------------
    {
        setupProc(proc);
        const int32 n = 48000;
        const double a200 = 0.5, a5k = 1.0;
        std::vector<float> inL(n), inR(n);
        for (int32 i = 0; i < n; ++i)
        {
            const double t = i / kSampleRate;
            const double s = a200 * std::sin(2.0 * kPi * 200.0 * t)
                            + a5k * std::sin(2.0 * kPi * 5000.0 * t);
            inL[i] = inR[i] = (float)s;
        }
        std::vector<float> outL, outR;
        processBlock(proc, inL, inR, outL, outR);

        const double out200 = amplitudeAt(outL, n / 2, n / 2, 200.0);
        const double out5k = amplitudeAt(outL, n / 2, n / 2, 5000.0);
        check(std::fabs(out200 - a200) / a200 < 0.05, "parallel: 200 Hz preserved while 5 kHz reduced");
        check(out5k < a5k * 0.7, "parallel: 5 kHz reduced");
        std::printf("      parallel 200Hz %.3f -> %.3f, 5kHz %.3f -> %.3f\n",
                    a200, out200, a5k, out5k);
    }

    // --- 6. full mode reduces the whole signal ----------------------------
    {
        DeEsserProcessor p;
        p.initialize(nullptr);
        p.setupProcessing(setup);
        p.setActive(true);
        p.setProcessing(true);
        p.setParam(kModeId, 0.0f); // full-signal mode
        p.setParam(kThreshId, 0.8f); // -12 dB
        p.setParam(kRatioId, 0.33333f); // 4:1

        const int32 n = 48000;
        const double a200 = 0.5, a5k = 1.0;
        std::vector<float> inL(n), inR(n);
        for (int32 i = 0; i < n; ++i)
        {
            const double t = i / kSampleRate;
            const double s = a200 * std::sin(2.0 * kPi * 200.0 * t)
                            + a5k * std::sin(2.0 * kPi * 5000.0 * t);
            inL[i] = inR[i] = (float)s;
        }
        std::vector<float> outL, outR;
        processBlock(p, inL, inR, outL, outR);

        const double out200 = amplitudeAt(outL, n / 2, n / 2, 200.0);
        check(out200 < a200 * 0.7, "full mode: 200 Hz is also reduced (whole-signal gain)");
        std::printf("      full-mode 200Hz %.3f -> %.3f (reduced)\n", a200, out200);
    }

    // --- 7. ratio sensitivity: higher ratio -> more reduction -------------
    {
        // Two fresh processors at ratio 2 and ratio 4, same 5 kHz level.
        auto runAtRatio = [&](float ratioNorm) -> double {
            DeEsserProcessor p;
            p.initialize(nullptr);
            p.setupProcessing(setup);
            p.setActive(true);
            p.setProcessing(true);
            p.setParam(kRatioId, ratioNorm);
            const int32 n = 48000;
            std::vector<float> inL(n), inR(n);
            fillTone(inL, 5000.0, std::pow(10.0, 6.0 / 20.0), n);
            inR = inL;
            std::vector<float> outL, outR;
            processBlock(p, inL, inR, outL, outR);
            return amplitudeAt(outL, n / 2, n / 2, 5000.0);
        };
        // ratio 2 -> norm (2-1)/9 = 0.111 ; ratio 4 -> (4-1)/9 = 0.333
        const double outR2 = runAtRatio(0.1111f);
        const double outR4 = runAtRatio(0.3333f);
        check(outR4 < outR2, "ratio 4 reduces more than ratio 2");
        std::printf("      ratio2 out5k %.3f, ratio4 out5k %.3f\n", outR2, outR4);
    }

    // --- 8. no clipping on a loud, makeup-heavy signal --------------------
    {
        setupProc(proc);
        const int32 n = 48000;
        std::vector<float> inL(n), inR(n);
        fillTone(inL, 5000.0, 1.4f, n);
        inR = inL;
        std::vector<float> outL, outR;
        processBlock(proc, inL, inR, outL, outR);
        float peak = 0.0f;
        for (float v : outL)
            peak = std::max(peak, std::fabs(v));
        check(peak <= 1.0f + 1.0e-4f, "output never exceeds 1.0 (safety clip)");
        std::printf("      peak %.4f\n", peak);
    }

    // --- 9. bypass passes the dry signal through --------------------------
    {
        DeEsserProcessor p;
        p.initialize(nullptr);
        p.setupProcessing(setup);
        p.setActive(true);
        p.setProcessing(true);
        p.setParam(kBypassId, 1.0f); // bypass ON

        const int32 n = 48000;
        std::vector<float> inL(n), inR(n);
        fillTone(inL, 5000.0, std::pow(10.0, 6.0 / 20.0), n); // loud sibilant
        inR = inL;
        std::vector<float> outL, outR;
        processBlock(p, inL, inR, outL, outR);

        float maxErr = 0.0f;
        for (int32 i = 0; i < n; ++i)
            maxErr = std::max(maxErr, std::fabs(outL[i] - inL[i]));
        check(maxErr < 1.0e-6f, "bypass passes the dry signal unchanged");
        check(grMeterDb().load(std::memory_order_relaxed) == 0.0f, "bypass clears the GR meter");
        std::printf("      bypass max error %.2e\n", maxErr);
    }

    std::printf("\n%s\n", gFailures == 0 ? "ALL DSP TESTS PASSED" : "DSP TESTS FAILED");
    return gFailures == 0 ? 0 : 1;
}
