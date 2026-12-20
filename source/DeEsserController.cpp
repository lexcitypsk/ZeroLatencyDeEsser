#include "DeEsserController.h"
#include "DeEsserView.h"
#if defined(_WIN32)
#include "DeEsserViewWin.h"
#endif
#include "DeEsserIDs.h"
#include "base/source/fstreamer.h"

#include <cstring>

namespace Steinberg {
namespace Vst {
namespace DeEsser {

tresult PLUGIN_API DeEsserController::initialize(FUnknown* context)
{
    tresult res = EditController::initialize(context);
    if (res == kResultTrue)
    {
        // Bypass (button, marked as the bypass param).
        parameters.addParameter(new Parameter(
            STR16("Bypass"), kBypassId, nullptr,
            0.0, 1.0,
            ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass,
            kRootUnitId, nullptr));

        // Frequency of the sibilance detection band, Hz (linear).
        parameters.addParameter(new RangeParameter(
            STR16("Frequency"), kFreqId, STR16("Hz"),
            kFreqMinHz, kFreqMaxHz, kFreqDefaultHz,
            0, ParameterInfo::kCanAutomate, kRootUnitId, nullptr));

        // Detection band width (filter Q).
        parameters.addParameter(new RangeParameter(
            STR16("Bandwidth"), kBandId, STR16("Q"),
            kBandMinQ, kBandMaxQ, kBandDefaultQ,
            0, ParameterInfo::kCanAutomate, kRootUnitId, nullptr));

        // Threshold in dBFS.
        parameters.addParameter(new RangeParameter(
            STR16("Threshold"), kThreshId, STR16("dB"),
            kThreshMinDb, kThreshMaxDb, kThreshDefaultDb,
            0, ParameterInfo::kCanAutomate, kRootUnitId, nullptr));

        // Ratio.
        parameters.addParameter(new RangeParameter(
            STR16("Ratio"), kRatioId, STR16(":1"),
            kRatioMin, kRatioMax, kRatioDefault,
            0, ParameterInfo::kCanAutomate, kRootUnitId, nullptr));

        // Attack (ms).
        parameters.addParameter(new RangeParameter(
            STR16("Attack"), kAttackId, STR16("ms"),
            kAttackMinMs, kAttackMaxMs, kAttackDefaultMs,
            0, ParameterInfo::kCanAutomate, kRootUnitId, nullptr));

        // Release (ms).
        parameters.addParameter(new RangeParameter(
            STR16("Release"), kReleaseId, STR16("ms"),
            kReleaseMinMs, kReleaseMaxMs, kReleaseDefaultMs,
            0, ParameterInfo::kCanAutomate, kRootUnitId, nullptr));

        // Mode: 0 = full-signal, 1 = parallel (band) reduction. Two steps,
        // defaulting to Parallel (1.0) to match the processor.
        parameters.addParameter(new Parameter(
            STR16("Mode"), kModeId, STR16("Full/Parallel"),
            1.0, 1,
            ParameterInfo::kCanAutomate,
            kRootUnitId, nullptr));

        // Make-up gain (dB).
        parameters.addParameter(new RangeParameter(
            STR16("MakeUp"), kMakeupId, STR16("dB"),
            0.0, kMakeupMaxDb, kMakeupDefaultDb,
            0, ParameterInfo::kCanAutomate, kRootUnitId, nullptr));
    }
    return res;
}

tresult PLUGIN_API DeEsserController::terminate()
{
    return EditController::terminate();
}

tresult PLUGIN_API DeEsserController::queryInterface(const TUID _iid, void** obj)
{
    if (obj && std::memcmp(_iid, kAnalyzerPeerIID, sizeof(TUID)) == 0)
    {
        addRef();
        *obj = static_cast<IAnalyzerPeer*>(this);
        return kResultTrue;
    }
    return EditController::queryInterface(_iid, obj);
}

tresult PLUGIN_API DeEsserController::setState(IBStream* state)
{
    if (!state)
        return kResultFalse;

    IBStreamer streamer(state, kLittleEndian);
    auto readParam = [&](Vst::ParamID id, float fallback) -> bool {
        float value = fallback;
        if (streamer.readFloat(value) == false)
            return false;
        if (auto* param = getParameterObject(id))
            param->setNormalized(std::max(0.0f, std::min(1.0f, value)));
        return true;
    };

    if (!readParam(kFreqId, 0.5f))
        return kResultFalse;
    if (!readParam(kBandId, 0.5f))
        return kResultFalse;
    if (!readParam(kThreshId, 0.5f))
        return kResultFalse;
    if (!readParam(kRatioId, 0.4f))
        return kResultFalse;
    if (!readParam(kAttackId, 0.4f))
        return kResultFalse;
    if (!readParam(kReleaseId, 0.5f))
        return kResultFalse;
    if (!readParam(kModeId, 1.0f))
        return kResultFalse;
    if (!readParam(kMakeupId, 0.0f))
        return kResultFalse;

    int32 bypassValue = 0;
    if (streamer.readInt32(bypassValue))
    {
        if (auto* param = getParameterObject(kBypassId))
            param->setNormalized(bypassValue > 0 ? 1.0f : 0.0f);
    }

    return kResultTrue;
}

tresult PLUGIN_API DeEsserController::getState(IBStream* state)
{
    if (!state)
        return kResultFalse;

    IBStreamer streamer(state, kLittleEndian);

    auto writeParam = [&](Vst::ParamID id, float fallback) {
        float value = fallback;
        if (auto* param = getParameterObject(id))
            value = param->getNormalized();
        streamer.writeFloat(value);
    };

    writeParam(kFreqId, 0.5f);
    writeParam(kBandId, 0.5f);
    writeParam(kThreshId, 0.5f);
    writeParam(kRatioId, 0.4f);
    writeParam(kAttackId, 0.4f);
    writeParam(kReleaseId, 0.5f);
    writeParam(kModeId, 1.0f);
    writeParam(kMakeupId, 0.0f);

    int32 bypassValue = 0;
    if (auto* param = getParameterObject(kBypassId))
        bypassValue = param->getNormalized() >= 0.5f ? 1 : 0;
    streamer.writeInt32(bypassValue);

    return kResultTrue;
}

IPlugView* PLUGIN_API DeEsserController::createView(FIDString name)
{
    if (name && strcmp(name, "editor") == 0)
    {
#if defined(_WIN32)
        // Windows: native editor view via HWND + GDI+.
        return new DeEsserViewWin(this);
#else
        return new DeEsserView(this);
#endif
    }
    return nullptr;
}

} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
