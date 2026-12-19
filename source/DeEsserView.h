#pragma once

#include <atomic>

#include "pluginterfaces/gui/iplugview.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

namespace Steinberg {
namespace Vst {
namespace DeEsser {

// Custom IPlugView implemented with a native macOS NSView (no VSTGUI).
class DeEsserView : public IPlugView
{
public:
    explicit DeEsserView(EditController* pController);
    ~DeEsserView();

    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override;
    tresult PLUGIN_API attached(void* parent, FIDString type) override;
    tresult PLUGIN_API removed() override;
    tresult PLUGIN_API onWheel(float distance) override { return kResultFalse; }
    tresult PLUGIN_API onKeyDown(char16 key, int16 keyCode, int16 modifiers) override { return kResultFalse; }
    tresult PLUGIN_API onKeyUp(char16 key, int16 keyCode, int16 modifiers) override { return kResultFalse; }
    tresult PLUGIN_API getSize(ViewRect* size) override;
    tresult PLUGIN_API onSize(ViewRect* newSize) override;
    tresult PLUGIN_API onFocus(TBool state) override { return kResultTrue; }
    tresult PLUGIN_API setFrame(IPlugFrame* frame) override
    {
        fFrame = frame;
        return kResultTrue;
    }
    tresult PLUGIN_API canResize() override { return kResultFalse; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* rect) override { return kResultFalse; }

    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override;
    uint32 PLUGIN_API addRef() override;
    uint32 PLUGIN_API release() override;

private:
    EditController* fController;
    void* fNativeView; // NSView* (retained through CoreFoundation)
    IPlugFrame* fFrame;
    std::atomic<uint32> fRefCount;
};

} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
