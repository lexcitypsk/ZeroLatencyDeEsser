#pragma once

#include "public.sdk/source/vst/vsteditcontroller.h"
#include "DeEsserAnalyzer.h"
#include "DeEsserIDs.h"

namespace Steinberg {
namespace Vst {
namespace DeEsser {

class DeEsserController : public EditController, public IAnalyzerPeer
{
public:
    DeEsserController() {}
    ~DeEsserController() {}

    tresult PLUGIN_API initialize(FUnknown* context) override;
    tresult PLUGIN_API terminate() override;

    tresult PLUGIN_API setState(IBStream* state) override;
    tresult PLUGIN_API getState(IBStream* state) override;

    // Custom editor view (native AppKit NSView, see DeEsserView.mm).
    IPlugView* PLUGIN_API createView(FIDString name) override;

    // IAnalyzerPeer: gives the processor's audio tap to the editor.
    AnalyzerTap* PLUGIN_API getAnalyzerTap() override { return &analyzerTap_; }
    void PLUGIN_API releasePeer() override { release(); }
    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override;

    AnalyzerTap& analyzerTap() { return analyzerTap_; }
    const AnalyzerTap& analyzerTap() const { return analyzerTap_; }

    // Current gain reduction in dB (<= 0) for the host's meter (if any).
    float getGrMeterDb() const { return DeEsser::grMeterDb().load(std::memory_order_relaxed); }

private:
    AnalyzerTap analyzerTap_;
};

} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
