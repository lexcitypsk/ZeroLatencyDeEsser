#pragma once

// NOMINMAX keeps windows.h from defining min/max macros over std::min/std::max.
// The editor itself uses the Unicode (W) Win32 APIs explicitly.
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <atomic>
#include <string>

#include "pluginterfaces/gui/iplugview.h"
#include "public.sdk/source/vst/vsteditcontroller.h"
#include "DeEsserAnalyzer.h"

namespace Gdiplus { class Graphics; }

namespace Steinberg {
namespace Vst {
namespace DeEsser {

// Analyzer display constants (shared by the class and the file-local
// drawing helpers, so they live at namespace scope).
inline constexpr int kFftSize = 8192;
inline constexpr int kSpecCols = 164;
inline constexpr float kSpecMinDb = -60.0f;
inline constexpr float kSpecFloorDb = -80.0f;
inline constexpr float kSpecTopPad = 5.0f;
inline constexpr int kSpecHoldTicks = 9;

// Native Windows (HWND) implementation of the VST3 IPlugView editor.
// Mirrors the macOS NSView editor (DeEsserView.mm): bypass pill, the live
// sibilance analyzer card (spectrum + detector band), seven sliders with
// inline numeric fields, Full/Parallel toggle and the gain-reduction meter.
// Everything is owner-drawn from the shared tokens in DeEsserTheme.h with
// GDI+ shapes and GDI ClearType text, so it matches the macOS look.
class DeEsserViewWin : public IPlugView
{
public:
    explicit DeEsserViewWin(EditController* pController);
    ~DeEsserViewWin();

    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override;
    tresult PLUGIN_API attached(void* parent, FIDString type) override;
    tresult PLUGIN_API removed() override;
    tresult PLUGIN_API onWheel(float distance) override { return kResultFalse; }
    tresult PLUGIN_API onKeyDown(char16 key, int16 keyCode, int16 modifiers) override { return kResultFalse; }
    tresult PLUGIN_API onKeyUp(char16 key, int16 keyCode, int16 modifiers) override { return kResultFalse; }
    tresult PLUGIN_API getSize(ViewRect* size) override;
    tresult PLUGIN_API onSize(ViewRect* newSize) override;
    tresult PLUGIN_API onFocus(TBool state) override { return kResultTrue; }
    tresult PLUGIN_API setFrame(IPlugFrame* frame) override { fFrame = frame; return kResultTrue; }
    tresult PLUGIN_API canResize() override { return kResultFalse; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* rect) override { return kResultFalse; }

    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override;
    uint32 PLUGIN_API addRef() override;
    uint32 PLUGIN_API release() override;

    // Window-proc handlers (public because the window procedure lives in an
    // anonymous namespace in the implementation file).
    LRESULT ZdesOnCreate();
    void ZdesOnPaint(HDC dc);
    void ZdesHandleTimer();
    void ZdesOnLButtonDown(int x, int y);
    void ZdesOnLButtonUp(int x, int y);
    void ZdesOnMouseMove(int x, int y);
    void ZdesOnKeyDown(WPARAM key);
    void ZdesOnChar(wchar_t ch);
    void ZdesOnFocusChanged(bool focused);

private:
    // ---- resources ---------------------------------------------------------
    void ZdesEnsureFonts();
    void ZdesReleaseFonts();
    bool ZdesStartGdiplus();
    void ZdesStopGdiplus();

    // ---- drawing -----------------------------------------------------------
    void ZdesDrawShapes(Gdiplus::Graphics& g);
    void ZdesDrawAnalyzerShapes(Gdiplus::Graphics& g);
    void ZdesDrawTexts(HDC hdc);
    void ZdesDrawOverlays(HDC dc);

    // ---- analyzer (ported from the macOS ZDAnalyzerView) -------------------
    void ZdesRefreshAnalyzer();
    void ZdesAppendFrames(const AnalyzerTap::Frame* frames, uint32_t count);
    void ZdesComputeSpectrum();

    // ---- controller plumbing ----------------------------------------------
    double ZdesNorm(ParamID id) const;
    double ZdesValueFor(ParamID id) const;
    void ZdesSyncFromController();
    void ZdesPushParam(ParamID id, float normalized);
    void ZdesPushBypass();
    void ZdesPushMode(int segment);
    void ZdesSetSliderFromX(ParamID param, int x);
    void ZdesNudgeSlider(ParamID param, double deltaNorm);
    void ZdesToggleBypass();
    void ZdesToggleMode();

    // ---- editing -----------------------------------------------------------
    void ZdesStartEditing(ParamID param);
    void ZdesCommitEditing();
    void ZdesCancelEditing();
    void ZdesInsertChar(wchar_t ch);
    void ZdesCycleFocus(int direction);
    void ZdesRedraw();

    // ---- window / state ----------------------------------------------------
    HWND fChild;
    EditController* fController;
    IPlugFrame* fFrame;
    std::atomic<uint32> fRefCount;

    AnalyzerTap* fTap;

    // Analyzer display state (UI thread only).
    AnalyzerTap::Frame fHistory[kFftSize];
    uint32_t fHistoryCount;
    float fInDb[kSpecCols];
    float fOutDb[kSpecCols];
    bool fSpectrumReady;
    int fIdleTicks;
    float fFreqHz;
    float fBandQ;

    bool fBypassOn;

    ParamID fDragParam;    // slider currently dragged (0 = none)
    ParamID fFocusParam;   // last clicked / Tab-focused control (0 = none)

    bool fEditing;
    ParamID fEditingParam;
    std::wstring fEditBuffer;
    size_t fEditCaret;
    bool fEditSelectAll;

    HFONT fFontTitle;
    HFONT fFontCredit;
    HFONT fFontSubtitle;
    HFONT fFontLabel;
    HFONT fFontValue;
    HFONT fFontButton;
    HFONT fFontToggle;
    HFONT fFontAnalyzerTitle;
    HFONT fFontLegend;
    HFONT fFontSummary;
    HFONT fFontTick;

    int fLegendX[3];
    int fLegendItemW[3];

    ULONG_PTR fGdiplusToken;
    bool fGdiplusReady;
};

} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
