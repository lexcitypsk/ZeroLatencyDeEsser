#include "DeEsserProcessor.h"
#include "DeEsserAnalyzer.h"
#include "DeEsserIDs.h"
#include "base/source/fstreamer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Steinberg {
namespace Vst {
namespace DeEsser {

namespace {
inline float dbToLin(float db)
{
    return std::pow(10.0f, db / 20.0f);
}
inline float linToDb(float lin)
{
    if (lin < 1.0e-6f)
        return -120.0f;
    return 20.0f * std::log10(lin);
}
} // namespace

//------------------------------------------------------------------------
DeEsserProcessor::DeEsserProcessor()
{
    setControllerClass(kDeEsserControllerFUID);
}

DeEsserProcessor::~DeEsserProcessor() {}

//------------------------------------------------------------------------
tresult PLUGIN_API DeEsserProcessor::initialize(FUnknown* context)
{
    tresult result = AudioEffect::initialize(context);
    if (result == kResultTrue)
    {
        addAudioInput(STR16("Stereo In"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
        updateCoefficients();
    }
    return result;
}

tresult PLUGIN_API DeEsserProcessor::terminate()
{
    analyzerTap_.store(nullptr, std::memory_order_release);
    return AudioEffect::terminate();
}

tresult PLUGIN_API DeEsserProcessor::connect(IConnectionPoint* other)
{
    tresult result = AudioEffect::connect(other);
    if (result == kResultOk && other)
    {
        IAnalyzerPeer* peer = nullptr;
        if (other->queryInterface(kAnalyzerPeerIID, (void**)&peer) == kResultTrue && peer)
        {
            AnalyzerTap* tap = peer->getAnalyzerTap();
            peer->releasePeer();
            if (tap)
            {
                if (processSetup.sampleRate > 0.0)
                    tap->setSampleRate((float)processSetup.sampleRate);
                analyzerTap_.store(tap, std::memory_order_release);
            }
        }
    }
    return result;
}

tresult PLUGIN_API DeEsserProcessor::disconnect(IConnectionPoint* other)
{
    if (other)
    {
        IAnalyzerPeer* peer = nullptr;
        if (other->queryInterface(kAnalyzerPeerIID, (void**)&peer) == kResultTrue && peer)
        {
            if (analyzerTap_.load(std::memory_order_relaxed) == peer->getAnalyzerTap())
                analyzerTap_.store(nullptr, std::memory_order_release);
            peer->releasePeer();
        }
    }
    return AudioEffect::disconnect(other);
}

tresult PLUGIN_API DeEsserProcessor::setupProcessing(ProcessSetup& setup)
{
    tresult result = AudioEffect::setupProcessing(setup);
    if (result == kResultTrue)
    {
        if (AnalyzerTap* tap = analyzerTap_.load(std::memory_order_acquire))
            tap->setSampleRate((float)setup.sampleRate);
        updateCoefficients();
    }
    return result;
}

void DeEsserProcessor::resetState()
{
    bpL.reset();
    bpR.reset();
    rms2 = 0.0f;
    grDb = 0.0f;
    makeupSmooth = makeupLin;
    meterDb = 0.0f;
    grMeterDb().store(0.0f, std::memory_order_relaxed);
    if (AnalyzerTap* tap = analyzerTap_.load(std::memory_order_acquire))
        tap->resetStream();
}

tresult PLUGIN_API DeEsserProcessor::setActive(TBool state)
{
    if (state)
        resetState();
    return AudioEffect::setActive(state);
}

tresult PLUGIN_API DeEsserProcessor::setProcessing(TBool state)
{
    if (state)
    {
        bpL.reset();
        bpR.reset();
        rms2 = 0.0f;
        grDb = 0.0f;
        makeupSmooth = makeupLin;
    }
    return AudioEffect::setProcessing(state);
}

tresult PLUGIN_API DeEsserProcessor::setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                                        SpeakerArrangement* outputs, int32 numOuts)
{
    if (numIns == 1 && numOuts == 1 && inputs[0] == outputs[0])
        return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    return kResultFalse;
}

//------------------------------------------------------------------------
void DeEsserProcessor::updateCoefficients()
{
    const float sr = processSetup.sampleRate > 0.0 ? (float)processSetup.sampleRate : 48000.0f;

    // Detection band (RBJ band-pass, 0 dB constant peak gain).
    const float f0 = kFreqMinHz + (kFreqMaxHz - kFreqMinHz) * valueFreq;
    const float q = kBandMinQ + (kBandMaxQ - kBandMinQ) * valueBand;
    bpL.set(f0, q, sr);
    bpR.set(f0, q, sr);

    threshDb = kThreshMinDb + (kThreshMaxDb - kThreshMinDb) * valueThresh;
    ratio = kRatioMin + (kRatioMax - kRatioMin) * valueRatio;

    // Sample-rate-independent attack / release / RMS coefficients.
    const float atkMs = kAttackMinMs + (kAttackMaxMs - kAttackMinMs) * valueAttack;
    const float relMs = kReleaseMinMs + (kReleaseMaxMs - kReleaseMinMs) * valueRelease;
    const float atkSamples = std::max(atkMs * sr / 1000.0f, 1.0f);
    const float relSamples = std::max(relMs * sr / 1000.0f, 1.0f);
    const float rmsSamples = std::max(kRmsWindowMs * sr / 1000.0f, 1.0f);
    attackCoeff = 1.0f - std::exp(-1.0f / atkSamples);
    releaseCoeff = 1.0f - std::exp(-1.0f / relSamples);
    rmsCoeff = 1.0f - std::exp(-1.0f / rmsSamples);

    const float mk = kMakeupMaxDb * valueMakeup;
    makeupLin = dbToLin(mk);
    makeupCoeff = 1.0f - std::exp(-1.0f / std::max(0.020f * sr, 1.0f));

    parallel = valueMode >= 0.5f;
    bypass = valueBypass >= 0.5f;
}

//------------------------------------------------------------------------
void DeEsserProcessor::setParam(ParamID id, float normalized)
{
    switch (id)
    {
        case kBypassId: valueBypass = normalized; break;
        case kFreqId: valueFreq = normalized; break;
        case kBandId: valueBand = normalized; break;
        case kThreshId: valueThresh = normalized; break;
        case kRatioId: valueRatio = normalized; break;
        case kAttackId: valueAttack = normalized; break;
        case kReleaseId: valueRelease = normalized; break;
        case kModeId: valueMode = normalized; break;
        case kMakeupId: valueMakeup = normalized; break;
        default: return;
    }
    updateCoefficients();
}

//------------------------------------------------------------------------
tresult PLUGIN_API DeEsserProcessor::process(ProcessData& data)
{
    updateCoefficients();

    // ---- parameter changes (last point of each queue) -------------------
    if (data.inputParameterChanges)
    {
        const int32 numParamsChanged = data.inputParameterChanges->getParameterCount();
        for (int32 i = 0; i < numParamsChanged; ++i)
        {
            IParamValueQueue* queue = data.inputParameterChanges->getParameterData(i);
            if (!queue)
                continue;

            const int32 numPoints = queue->getPointCount();
            if (numPoints <= 0)
                continue;

            ParamValue value = 0.0;
            int32 sampleOffset = 0;
            if (queue->getPoint(numPoints - 1, sampleOffset, value) != kResultTrue)
                continue;

            switch (queue->getParameterId())
            {
                case kBypassId: valueBypass = (float)value; break;
                case kFreqId: valueFreq = (float)value; break;
                case kBandId: valueBand = (float)value; break;
                case kThreshId: valueThresh = (float)value; break;
                case kRatioId: valueRatio = (float)value; break;
                case kAttackId: valueAttack = (float)value; break;
                case kReleaseId: valueRelease = (float)value; break;
                case kModeId: valueMode = (float)value; break;
                case kMakeupId: valueMakeup = (float)value; break;
                default: break;
            }
        }
        updateCoefficients();
    }

    if (data.numSamples <= 0 || data.numInputs == 0 || data.numOutputs == 0)
        return kResultTrue;

    const int32 numChannels = std::min(data.inputs[0].numChannels, data.outputs[0].numChannels);
    if (numChannels <= 0)
        return kResultTrue;

    // The analyzer tap is fed from the audio thread with plain stores into
    // a lock-free ring; it never changes the processed output or latency.
    AnalyzerTap* tap = analyzerTap_.load(std::memory_order_acquire);
    if (tap)
        tap->beginBlock();

    // ---- bypass: pass the dry signal through ----------------------------
    if (bypass)
    {
        for (int32 ch = 0; ch < numChannels; ++ch)
        {
            const float* in = data.inputs[0].channelBuffers32[ch];
            float* out = data.outputs[0].channelBuffers32[ch];
            if (!out)
                continue;
            if (!in)
            {
                std::fill(out, out + data.numSamples, 0.0f);
                continue;
            }
            std::copy(in, in + data.numSamples, out);
        }
        if (tap)
        {
            const float* inL = data.inputs[0].channelBuffers32[0];
            const float* inR = (numChannels > 1) ? data.inputs[0].channelBuffers32[1] : nullptr;
            for (int32 i = 0; i < data.numSamples; ++i)
            {
                const float l = inL ? inL[i] : 0.0f;
                const float r = inR ? inR[i] : 0.0f;
                const float mono = (numChannels == 2) ? 0.5f * (l + r) : l;
                tap->push(mono, mono);
            }
            tap->endBlock();
        }
        meterDb = 0.0f;
        grMeterDb().store(0.0f, std::memory_order_relaxed);
        return kResultTrue;
    }

    // ---- de-ess ----------------------------------------------------------
    const int32 numSamples = data.numSamples;

    if (numChannels == 2)
    {
        const float* inL = data.inputs[0].channelBuffers32[0];
        const float* inR = data.inputs[0].channelBuffers32[1];
        float* outL = data.outputs[0].channelBuffers32[0];
        float* outR = data.outputs[0].channelBuffers32[1];
        if (!outL || !outR)
        {
            if (tap)
                tap->endBlock();
            return kResultTrue;
        }

        const bool useParallel = parallel;
        for (int32 i = 0; i < numSamples; ++i)
        {
            const float l = inL ? inL[i] : 0.0f;
            const float r = inR ? inR[i] : 0.0f;

            // Detection band, stereo-linked through the mono mix.
            const float bandL = bpL.process(l);
            const float bandR = bpR.process(r);
            const float mix = 0.5f * (bandL + bandR);

            // Fast RMS of the sibilant band.
            rms2 += rmsCoeff * (mix * mix - rms2);
            if (rms2 < 1.0e-12f)
                rms2 = 0.0f; // flush denormals in silence
            const float levelDb = linToDb(std::sqrt(rms2));

            // Feed-forward compression law.
            const float excess = levelDb - threshDb;
            const float targetGr = (excess > 0.0f)
                                        ? std::min(excess * (1.0f - 1.0f / ratio), kMaxGrDb)
                                        : 0.0f;

            // Causal envelope: attack when more reduction is needed,
            // otherwise release. No look-ahead.
            if (targetGr > grDb)
                grDb += (targetGr - grDb) * attackCoeff;
            else
                grDb += (targetGr - grDb) * releaseCoeff;

            const float g = dbToLin(-grDb) * (makeupSmooth += (makeupLin - makeupSmooth) * makeupCoeff);

            float yL, yR;
            if (useParallel)
            {
                // Reduce only the sibilant band, keep the rest untouched.
                yL = (l - bandL) + bandL * g;
                yR = (r - bandR) + bandR * g;
            }
            else
            {
                yL = l * g;
                yR = r * g;
            }

            // Safety clip (make-up may push peaks up).
            const float oL = std::clamp(yL, -1.0f, 1.0f);
            const float oR = std::clamp(yR, -1.0f, 1.0f);
            outL[i] = oL;
            outR[i] = oR;
            if (tap)
                tap->push(0.5f * (l + r), 0.5f * (oL + oR));
        }
    }
    else
    {
        const float* in = data.inputs[0].channelBuffers32[0];
        float* out = data.outputs[0].channelBuffers32[0];
        if (!out)
        {
            if (tap)
                tap->endBlock();
            return kResultTrue;
        }

        for (int32 i = 0; i < numSamples; ++i)
        {
            const float x = in ? in[i] : 0.0f;

            const float band = bpL.process(x);

            rms2 += rmsCoeff * (band * band - rms2);
            if (rms2 < 1.0e-12f)
                rms2 = 0.0f; // flush denormals in silence
            const float levelDb = linToDb(std::sqrt(rms2));

            const float excess = levelDb - threshDb;
            const float targetGr = (excess > 0.0f)
                                        ? std::min(excess * (1.0f - 1.0f / ratio), kMaxGrDb)
                                        : 0.0f;

            if (targetGr > grDb)
                grDb += (targetGr - grDb) * attackCoeff;
            else
                grDb += (targetGr - grDb) * releaseCoeff;

            const float g = dbToLin(-grDb) * (makeupSmooth += (makeupLin - makeupSmooth) * makeupCoeff);

            const float y = parallel ? ((x - band) + band * g) : (x * g);
            const float o = std::clamp(y, -1.0f, 1.0f);
            out[i] = o;
            if (tap)
                tap->push(x, o);
        }
    }

    if (tap)
        tap->endBlock();

    // ---- meter -----------------------------------------------------------
    // Instant attack, slow recovery to 0 (display only, does not affect sound).
    if (grDb > meterDb)
        meterDb = grDb;
    else
        meterDb += (grDb - meterDb) * 0.10f;
    grMeterDb().store(-meterDb, std::memory_order_relaxed);

    return kResultTrue;
}

//------------------------------------------------------------------------
tresult PLUGIN_API DeEsserProcessor::setState(IBStream* state)
{
    if (!state)
        return kResultFalse;

    IBStreamer streamer(state, kLittleEndian);
    auto readAll = [&](float* p, float def) -> bool {
        float v = def;
        if (!streamer.readFloat(v))
            return false;
        *p = std::clamp(v, 0.0f, 1.0f);
        return true;
    };

    if (!readAll(&valueFreq, valueFreq))
        return kResultFalse;
    if (!readAll(&valueBand, valueBand))
        return kResultFalse;
    if (!readAll(&valueThresh, valueThresh))
        return kResultFalse;
    if (!readAll(&valueRatio, valueRatio))
        return kResultFalse;
    if (!readAll(&valueAttack, valueAttack))
        return kResultFalse;
    if (!readAll(&valueRelease, valueRelease))
        return kResultFalse;
    if (!readAll(&valueMode, valueMode))
        return kResultFalse;
    if (!readAll(&valueMakeup, valueMakeup))
        return kResultFalse;

    int32 bypassValue = 0;
    if (streamer.readInt32(bypassValue))
        valueBypass = bypassValue ? 1.0f : 0.0f;

    updateCoefficients();
    resetState();
    return kResultTrue;
}

tresult PLUGIN_API DeEsserProcessor::getState(IBStream* state)
{
    if (!state)
        return kResultFalse;

    IBStreamer streamer(state, kLittleEndian);
    streamer.writeFloat(valueFreq);
    streamer.writeFloat(valueBand);
    streamer.writeFloat(valueThresh);
    streamer.writeFloat(valueRatio);
    streamer.writeFloat(valueAttack);
    streamer.writeFloat(valueRelease);
    streamer.writeFloat(valueMode);
    streamer.writeFloat(valueMakeup);
    streamer.writeInt32(valueBypass >= 0.5f ? 1 : 0);
    return kResultTrue;
}

} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
