// VST3 load + UI (GDI+) smoke test for the Windows build.
//
// Unlike dsp_test (which drives the processor directly), this runs the *whole*
// Windows plug-in the way a DAW does it: it loads the built
// ZeroLatencyDeEsser.vst3 DLL, instantiates the component and controller
// through the VST3 factory, runs one DSP block, then opens the native
// owner-drawn editor (DeEsserViewWin, HWND + GDI+), captures a PNG of it and
// drives the controls through window messages (bypass, mode, slider, typed
// value). A non-zero exit code means "the Windows build does not load /
// does not render / does not respond", which is exactly what CI should catch.
//
// Usage:
//   deesser_vst3_load_test.exe <path-to-*.vst3> [path-to-output.png]
//
// Windows only: it uses Win32 windows and GDI+. The file is compiled into a
// console app (SUBSYSTEM stays the default) so CI can read its PASS/FAIL output.
#if defined(_WIN32)

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <gdiplus.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/vsttypes.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/gui/iplugview.h"
#include "DeEsserIDs.h"
#include "DeEsserTheme.h"

namespace {

using Steinberg::IPluginFactory;
using Steinberg::PClassInfo;
using Steinberg::ViewRect;
using Steinberg::Vst::AudioBusBuffers;
using Steinberg::Vst::IComponent;
using Steinberg::Vst::IAudioProcessor;
using Steinberg::Vst::IEditController;
using Steinberg::Vst::ProcessData;
using Steinberg::Vst::ProcessSetup;
using Steinberg::IPlugView;
using namespace Steinberg::Vst::DeEsser;

constexpr double kSampleRate = 48000.0;
constexpr Steinberg::int32 kBlockSize = 512;

// Look up the PNG encoder installed with GDI+ instead of hard-coding a CLSID
// (the WIC/GDI+ codec set differs between Windows editions).
bool findPngEncoder(CLSID* out)
{
    UINT num = 0, bytes = 0;
    Gdiplus::GetImageEncodersSize(&num, &bytes);
    if (bytes == 0)
        return false;
    std::vector<BYTE> buffer(bytes);
    auto* codecs = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buffer.data());
    if (Gdiplus::GetImageEncoders(num, bytes, codecs) != Gdiplus::Status::Ok)
        return false;
    for (UINT i = 0; i < num; ++i)
    {
        if (codecs[i].MimeType && wcscmp(codecs[i].MimeType, L"image/png") == 0)
        {
            *out = codecs[i].Clsid;
            return true;
        }
    }
    return false;
}

int gFailures = 0;

void check(bool condition, const char* what)
{
    std::printf("%s: %s\n", condition ? "PASS" : "FAIL", what);
    std::fflush(stdout);
    if (!condition)
        ++gFailures;
}

void log(const char* what)
{
    std::printf("   %s\n", what);
    std::fflush(stdout);
}

//------------------------------------------------------------------------
// Minimal top-level window the editor is parented to.
//------------------------------------------------------------------------
LRESULT CALLBACK HostWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

BOOL CALLBACK FirstChildEnum(HWND hwnd, LPARAM lParam)
{
    *reinterpret_cast<HWND*>(lParam) = hwnd;
    return FALSE; // stop after the first child
}

std::wstring toWide(const std::string& utf8)
{
    if (utf8.empty())
        return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    std::wstring w((size_t)len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &w[0], len);
    return w;
}

float paramNorm(IEditController* controller, Steinberg::Vst::ParamID id)
{
    return controller ? controller->getParamNormalized(id) : -1.0f;
}

// Click a point in the editor's client area (logical pixels).
void click(HWND editor, int x, int y)
{
    const LPARAM pos = MAKELPARAM(x, y);
    SendMessageW(editor, WM_LBUTTONDOWN, MK_LBUTTON, pos);
    SendMessageW(editor, WM_LBUTTONUP, 0, pos);
}

void typeText(HWND editor, const char* ascii)
{
    for (const char* p = ascii; *p; ++p)
        SendMessageW(editor, WM_CHAR, (WPARAM)(unsigned char)*p, 0);
}

// Render the editor child to a file-backed PNG via GDI+ and PrintWindow.
// Returns true on success. Any GDI+ exception here is reported, not swallowed.
bool captureEditorPng(HWND editorHwnd, const std::string& outPathUtf8)
{
    RECT rect{};
    if (!GetWindowRect(editorHwnd, &rect))
    {
        log("could not get editor window rect");
        return false;
    }
    const int w = rect.right - rect.left;
    const int h = rect.bottom - rect.top;
    if (w <= 0 || h <= 0)
    {
        log("editor window has a non-positive size");
        return false;
    }

    HDC memDc = CreateCompatibleDC(nullptr);
    // 24-bit DIB section: opaque RGB, so the saved PNG has no stray alpha.
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 24;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap =
        memDc ? CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!memDc || !bitmap)
    {
        log("could not create a memory DC/DIB for capture");
        if (memDc)
            DeleteDC(memDc);
        return false;
    }
    HGDIOBJ oldBitmap = SelectObject(memDc, bitmap);

    // Ask the editor to paint itself into our DIB DC. PrintWindow is unreliable
    // for a hidden child window on a headless runner, while WM_PRINTCLIENT goes
    // straight to the editor's paint routine (the same one WM_PAINT uses).
    SendMessageW(editorHwnd, WM_PRINTCLIENT, (WPARAM)memDc, PRF_CLIENT);

    // Verify that the editor actually drew something: not all black, and more
    // than one colour (background + controls/analyzer).
    bool ok = false;
    const int stride = ((w * 3 + 3) & ~3);
    const unsigned char* px = static_cast<const unsigned char*>(bits);
    long nonBlack = 0;
    long varied = 0;
    if (px)
    {
        const unsigned char* p0 = px;
        for (int y = 0; y < h; ++y)
        {
            const unsigned char* row = px + y * stride;
            for (int x = 0; x < w; ++x)
            {
                const unsigned char* p = row + x * 3;
                if (p[0] || p[1] || p[2])
                    ++nonBlack;
                if (p[0] != p0[0] || p[1] != p0[1] || p[2] != p0[2])
                    ++varied;
            }
        }
    }
    log(std::string("capture pixels: non-black=" + std::to_string(nonBlack) + "/" +
                    std::to_string((long)w * h) + ", varied=" + std::to_string(varied))
            .c_str());
    const bool painted = nonBlack > (long)w * h / 2 && varied > 1000;
    if (!painted)
        log("editor painted a blank/uniform frame");

    if (painted)
    {
        try
        {
            CLSID pngEncoder{};
            if (!findPngEncoder(&pngEncoder))
            {
                log("no PNG encoder reported by GDI+");
            }
            else
            {
                Gdiplus::Bitmap bmp(bitmap, (HPALETTE)nullptr);
                std::wstring out = toWide(outPathUtf8);
                if (bmp.Save(out.c_str(), &pngEncoder, nullptr) == Gdiplus::Status::Ok)
                {
                    ok = true;
                    log(std::string("editor captured to PNG (" + std::to_string(w) + "x" +
                                    std::to_string(h) + ") -> " + outPathUtf8).c_str());
                }
                else
                {
                    log("GDI+ reported it could not write the PNG");
                }
            }
        }
        catch (...)
        {
            log("GDI+ exception while saving PNG");
        }
    }

    SelectObject(memDc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memDc);
    return ok;
}

} // namespace

int main(int argc, char** argv)
{
    // --- 0. Resolve inputs -------------------------------------------------
    std::string vst3Path = argc > 1 ? argv[1] : "ZeroLatencyDeEsser.vst3";
    std::string pngPath = argc > 2 ? argv[2] : "deesser_editor.png";
    log(("loading plug-in: " + vst3Path).c_str());

    // --- 1. Load the plug-in DLL and get its VST3 factory ------------------
    HMODULE hModule = LoadLibraryW(toWide(vst3Path).c_str());
    if (!hModule)
    {
        std::printf("FAIL: LoadLibrary failed (error %lu)\n", GetLastError());
        std::fflush(stdout);
        return 1;
    }
    check(hModule != nullptr, "LoadLibrary(ZeroLatencyDeEsser.vst3)");

    // VST3 exports the factory entry point as a C++ function, so on Windows/MSVC
    // its name is mangled (the SDK's PLUGIN_API is empty on x64). Resolve it by
    // trying the plain name first, then the x64 mangled form.
    using GetPluginFactoryFn = IPluginFactory* (*)();
    const char* entryNames[] = {
        "GetPluginFactory",
        "?GetPluginFactory@@YAPEAVIPluginFactory@Steinberg@@XZ",
    };
    GetPluginFactoryFn getFactory = nullptr;
    for (const char* name : entryNames)
    {
        GetPluginFactoryFn fn = reinterpret_cast<GetPluginFactoryFn>(GetProcAddress(hModule, name));
        if (fn)
        {
            getFactory = fn;
            log(std::string("resolved GetPluginFactory via export: " + std::string(name)).c_str());
            break;
        }
    }
    check(getFactory != nullptr, "exported entry point GetPluginFactory() found");
    if (!getFactory)
    {
        std::printf("   tried export names: %s, %s\n", entryNames[0], entryNames[1]);
        std::fflush(stdout);
        FreeLibrary(hModule);
        return 1;
    }

    IPluginFactory* factory = getFactory();
    check(factory != nullptr, "factory instantiated");
    if (!factory)
    {
        FreeLibrary(hModule);
        return 1;
    }

    const Steinberg::int32 classCount = factory->countClasses();
    log(std::string("factory reports ").append(std::to_string(classCount)).append(
        " class(es)").c_str());
    check(classCount >= 2, "at least a processor and a controller class are exported");

    // --- 2. Instantiate component + controller -----------------------------
    IComponent* component = nullptr;
    IAudioProcessor* processor = nullptr;
    IEditController* controller = nullptr;

    for (Steinberg::int32 i = 0; i < classCount; ++i)
    {
        PClassInfo info{};
        if (factory->getClassInfo(i, &info) != Steinberg::kResultTrue)
            continue;

        void* rawComponent = nullptr;
        if (!component &&
            factory->createInstance(info.cid, IComponent::iid.toTUID(),
                                    &rawComponent) == Steinberg::kResultTrue &&
            rawComponent)
        {
            IComponent* c = static_cast<IComponent*>(rawComponent);
            void* rawProcessor = nullptr;
            if (c->queryInterface(IAudioProcessor::iid.toTUID(), &rawProcessor) ==
                    Steinberg::kResultTrue &&
                rawProcessor)
            {
                component = c;
                processor = static_cast<IAudioProcessor*>(rawProcessor);
            }
            else
            {
                c->release();
            }
        }

        void* rawController = nullptr;
        if (!controller &&
            factory->createInstance(info.cid, IEditController::iid.toTUID(),
                                    &rawController) == Steinberg::kResultTrue &&
            rawController)
        {
            controller = static_cast<IEditController*>(rawController);
        }
    }

    check(component != nullptr, "component (IComponent) created from factory");
    check(processor != nullptr, "component exposes IAudioProcessor");
    check(controller != nullptr, "controller (IEditController) created from factory");
    if (!component || !processor || !controller)
    {
        if (processor)
            processor->release();
        if (component)
            component->release();
        if (controller)
            controller->release();
        factory->release();
        FreeLibrary(hModule);
        return 1;
    }

    check(component->initialize(nullptr) == Steinberg::kResultTrue, "component initialize()");
    check(controller->initialize(nullptr) == Steinberg::kResultTrue, "controller initialize()");

    // --- 3. Run one DSP block (proves the audio path executes) -------------
    ProcessSetup setup{};
    setup.processMode = Steinberg::Vst::kRealtime;
    setup.symbolicSampleSize = Steinberg::Vst::kSample32;
    setup.maxSamplesPerBlock = kBlockSize;
    setup.sampleRate = kSampleRate;

    check(processor->setupProcessing(setup) == Steinberg::kResultTrue,
          "processor setupProcessing()");
    check(component->setActive(1) == Steinberg::kResultTrue, "component setActive(true)");
    // AudioEffect::setProcessing is a no-op that returns kNotImplemented in the
    // SDK; accept either kResultOk (overridden) or kNotImplemented.
    {
        const Steinberg::tresult sp = processor->setProcessing(1);
        check(sp == Steinberg::kResultTrue || sp == Steinberg::kNotImplemented,
              "processor setProcessing(true)");
    }

    {
        std::vector<float> inL(kBlockSize, 0.0f), inR(kBlockSize, 0.0f);
        std::vector<float> outL(kBlockSize, 0.0f), outR(kBlockSize, 0.0f);

        const float amplitude = std::pow(10.0f, 6.0f / 20.0f); // +6 dBFS sine
        for (int i = 0; i < kBlockSize; ++i)
        {
            const float s = amplitude *
                           std::sin(2.0f * 3.14159265358979f * 5000.0f * i / (float)kSampleRate);
            inL[i] = s;
            inR[i] = s;
        }

        AudioBusBuffers input{};
        input.numChannels = 2;
        float* inChannels[2] = {inL.data(), inR.data()};
        input.channelBuffers32 = inChannels;

        AudioBusBuffers output{};
        output.numChannels = 2;
        float* outChannels[2] = {outL.data(), outR.data()};
        output.channelBuffers32 = outChannels;

        ProcessData data{};
        data.numSamples = kBlockSize;
        data.numInputs = 1;
        data.numOutputs = 1;
        data.inputs = &input;
        data.outputs = &output;

        check(processor->process(data) == Steinberg::kResultTrue,
              "processor process() runs one block");
        check(processor->getLatencySamples() == 0, "processor reports zero latency");
        check(processor->getTailSamples() == Steinberg::Vst::kNoTail, "processor reports no tail");
    }

    {
        const Steinberg::tresult sp = processor->setProcessing(0);
        check(sp == Steinberg::kResultTrue || sp == Steinberg::kNotImplemented,
              "processor setProcessing(false)");
    }
    check(component->setActive(0) == Steinberg::kResultTrue, "component setActive(false)");
    component->terminate();

    // --- 4. Open the native editor (HWND + GDI+) ---------------------------
    IPlugView* view = controller->createView("editor");
    check(view != nullptr, "controller createView(\"editor\") returns an IPlugView");
    if (view)
    {
        check(view->isPlatformTypeSupported("HWND") == Steinberg::kResultTrue,
              "editor supports the HWND platform type");

        ViewRect size{};
        if (view->getSize(&size) == Steinberg::kResultTrue)
        {
            log(std::string("editor size = ").append(std::to_string(size.right - size.left)).append(
                    "x").append(std::to_string(size.bottom - size.top)).append(" px")
                .c_str());
            check(size.right - size.left == Theme::EditorWidth &&
                      size.bottom - size.top == Theme::EditorHeight,
                  "editor reports 560x480 logical pixels");

            // Register a minimal parent class and create the off-screen parent
            // window the editor will be attached to.
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = HostWndProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = L"ZDesHostParentWindow";
            wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
            if (!RegisterClassExW(&wc))
                log("RegisterClassExW for the host parent failed (continuing)");

            const int parentW = size.right - size.left;
            const int parentH = size.bottom - size.top;
            HWND parent = CreateWindowExW(
                0, L"ZDesHostParentWindow", L"ZDES host",
                WS_OVERLAPPED | WS_CLIPCHILDREN, 0, 0, parentW, parentH,
                nullptr, nullptr, wc.hInstance, nullptr);
            check(parent != nullptr, "host parent window created");

            if (parent)
            {
                check(view->attached(reinterpret_cast<void*>(parent), "HWND") ==
                          Steinberg::kResultTrue,
                      "editor attached() to the host parent");

                HWND editorHwnd = nullptr;
                EnumChildWindows(parent, FirstChildEnum, reinterpret_cast<LPARAM>(&editorHwnd));
                check(editorHwnd != nullptr, "editor child HWND is live after attached()");

                if (editorHwnd)
                {
                    // Let the 30 ms timer fire and the window paint (GDI+) a few
                    // times so the captured frame is fully rendered.
                    MSG msg{};
                    for (int i = 0; i < 30; ++i)
                    {
                        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                        {
                            TranslateMessage(&msg);
                            DispatchMessageW(&msg);
                        }
                        Sleep(30);
                    }
                    UpdateWindow(editorHwnd);

                    // Rendering is part of the editor contract: WM_PAINT and
                    // WM_PRINTCLIENT share the same paint routine, so a blank
                    // capture means the GDI+ editor is broken, not just that CI
                    // lacks a display.
                    const bool captured = captureEditorPng(editorHwnd, pngPath);
                    check(captured, "editor rendered and captured to a non-blank 560x480 PNG");
                    if (!captured)
                        log("NOTE: editor capture failed (see pixels / GDI+ messages above)");
                    std::fflush(stdout);

                    // --- 5. Drive the controls through window messages -----
                    // Bypass pill (BypassX/Y/Width/Height in DeEsserTheme.h).
                    const int bpx = Theme::BypassX + Theme::BypassWidth / 2;
                    const int bpy = Theme::BypassY + Theme::BypassHeight / 2;
                    click(editorHwnd, bpx, bpy);
                    check(paramNorm(controller, kBypassId) >= 0.5f,
                          "click Bypass -> controller bypass = 1");
                    click(editorHwnd, bpx, bpy);
                    check(paramNorm(controller, kBypassId) < 0.5f,
                          "click Bypass again -> controller bypass = 0");

                    // Mode toggle: left half = FULL (0), right half = PARALLEL (1).
                    const int modeY = Theme::Row4SliderY + Theme::ToggleHeight / 2;
                    click(editorHwnd, Theme::ColRightX + Theme::ColWidth / 4, modeY);
                    check(paramNorm(controller, kModeId) < 0.5f,
                          "click FULL half -> controller mode = 0");
                    click(editorHwnd, Theme::ColRightX + 3 * Theme::ColWidth / 4, modeY);
                    check(paramNorm(controller, kModeId) >= 0.5f,
                          "click PARALLEL half -> controller mode = 1");

                    // Frequency slider: click its centre -> 7 kHz (norm 0.5).
                    const int sliderY = Theme::Row1SliderY + Theme::SliderHeight / 2;
                    click(editorHwnd, Theme::ColLeftX + Theme::ColWidth / 2, sliderY);
                    check(std::fabs(paramNorm(controller, kFreqId) - 0.5f) < 0.01f,
                          "click Frequency slider centre -> controller freq ~ 0.5 (7 kHz)");

                    // Numeric field: type "3.5 kHz" + Enter -> 3500 Hz (norm 0.15).
                    const int fieldX = Theme::ColLeftX + Theme::ColWidth - Theme::ValueWidth + 20;
                    const int fieldY = Theme::Row1LabelY + Theme::LabelHeight / 2;
                    click(editorHwnd, fieldX, fieldY);
                    typeText(editorHwnd, "3.5 kHz");
                    SendMessageW(editorHwnd, WM_KEYDOWN, VK_RETURN, 0);
                    check(std::fabs(paramNorm(controller, kFreqId) - 0.15f) < 0.005f,
                          "type \"3.5 kHz\" + Enter -> controller freq ~ 0.15 (3500 Hz)");

                    // Invalid text keeps the previous value.
                    click(editorHwnd, fieldX, fieldY);
                    typeText(editorHwnd, "abc");
                    SendMessageW(editorHwnd, WM_KEYDOWN, VK_RETURN, 0);
                    check(std::fabs(paramNorm(controller, kFreqId) - 0.15f) < 0.005f,
                          "invalid typed value keeps controller freq unchanged");
                }

                view->removed();
                DestroyWindow(parent);
            }

            view->release();
        }
        else
        {
            log("editor getSize() failed; skipping attach/capture");
            view->release();
        }
    }

    controller->terminate();
    controller->release();
    processor->release();
    component->release();
    factory->release();
    FreeLibrary(hModule);

    std::printf("\n%s\n",
                gFailures == 0 ? "ALL VST3 LOAD/UI TESTS PASSED" : "VST3 LOAD/UI TESTS FAILED");
    return gFailures == 0 ? 0 : 1;
}

#else

// On non-Windows hosts there is no Win32/GDI+ editor to drive, so this target is
// only built for Windows. The DSP-level guarantees live in dsp_test instead.
#include <cstdio>

int main()
{
    std::printf("vst3_load_test is a Windows-only target; skipped on this platform.\n");
    return 0;
}

#endif
