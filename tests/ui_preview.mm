//------------------------------------------------------------------------
// DeEsser editor preview + UI regression harness.
//
// Builds the real AppKit editor off-screen, writes PNG snapshots and checks
// that both directions work:
//   - controller/host automation -> sliders, fields, toggle, band, meter
//   - sliders, typed values, bypass button, mode toggle -> controller
//
// Usage: ./deesser_ui_preview [output-directory]
//------------------------------------------------------------------------
#import <Cocoa/Cocoa.h>
#include "DeEsserAnalyzer.h"
#include "DeEsserAnalyzerView.h"
#include "DeEsserController.h"
#include "DeEsserIDs.h"
#include "DeEsserProcessor.h"
#include "DeEsserTheme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace Steinberg::Vst::DeEsser;

static int gFailures = 0;

static void check(bool condition, const char* what)
{
    std::printf("%s: %s\n", condition ? "PASS" : "FAIL", what);
    if (!condition)
        ++gFailures;
}

static void pump(NSTimeInterval seconds)
{
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

static void collectSubviews(NSView* view, NSMutableArray<NSView*>* out)
{
    for (NSView* sub in view.subviews)
    {
        [out addObject:sub];
        collectSubviews(sub, out);
    }
}

static NSView* findByTag(NSArray<NSView*>* all, NSInteger tag, Class cls)
{
    for (NSView* v in all)
        if ([v isKindOfClass:cls] && [v tag] == tag)
            return v;
    return nil;
}

static NSView* findByClassContains(NSArray<NSView*>* all, NSString* needle)
{
    for (NSView* v in all)
        if ([NSStringFromClass([v class]) containsString:needle])
            return v;
    return nil;
}

static BOOL writeSnapshot(NSView* view, NSString* path)
{
    [view layoutSubtreeIfNeeded];
    [view displayIfNeeded];
    const NSRect bounds = view.bounds;
    NSBitmapImageRep* rep = [view bitmapImageRepForCachingDisplayInRect:bounds];
    if (!rep)
        return NO;
    [view cacheDisplayInRect:bounds toBitmapImageRep:rep];
    NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    return png && [png writeToFile:path atomically:YES];
}

static void setNormalized(EditController* controller, ParamID id, double norm)
{
    controller->setParamNormalized(id, norm);
}

// ---- real-time processor helpers for the end-to-end analyzer test -------
static void processStereoBlock(DeEsserProcessor& proc, const std::vector<float>& inL,
                               const std::vector<float>& inR,
                               std::vector<float>& outL, std::vector<float>& outR)
{
    outL.assign(inL.size(), 0.0f);
    outR.assign(inL.size(), 0.0f);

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

// Feeds a musical mix: low body (220 Hz), mid presence (1.4 kHz) and a loud
// sibilant (7.5 kHz) that the de-esser should pull down.
static void feedAnalyzerSignal(DeEsserProcessor& proc, double seconds)
{
    const double sr = 48000.0;
    const double pi = 3.14159265358979323846;
    const int blockSize = 512;
    const int total = (int)(seconds * sr);
    for (int start = 0; start < total; start += blockSize)
    {
        const int n = std::min(blockSize, total - start);
        std::vector<float> inL((size_t)n), inR((size_t)n), outL, outR;
        for (int i = 0; i < n; ++i)
        {
            const double t = (double)(start + i) / sr;
            const double s = 0.24 * std::sin(2.0 * pi * 220.0 * t)
                           + 0.13 * std::sin(2.0 * pi * 1400.0 * t)
                           + 0.80 * std::sin(2.0 * pi * 7500.0 * t);
            inL[(size_t)i] = inR[(size_t)i] = (float)s;
        }
        processStereoBlock(proc, inL, inR, outL, outR);
    }
}

// Feeds a voice-like broadband showcase signal for the analyzer snapshot:
// formant-shaped noisy body (resonances around 430 Hz, 1.5 kHz and 2.9 kHz),
// a low white-noise floor and a sibilant noise burst around 7 kHz that starts
// 170 ms before the end so the last FFT window is fully inside the burst.
static void feedShowcaseSignal(DeEsserProcessor& proc, double seconds)
{
    const double sr = 48000.0;
    const double total = seconds * sr;
    const int totalSamples = (int)total;

    struct BiquadBP
    {
        double b0 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        void set(double f0, double q, double fs)
        {
            const double pi = 3.14159265358979323846;
            const double w0 = 2.0 * pi * f0 / fs;
            const double c = std::cos(w0);
            const double a = std::sin(w0) / (2.0 * q);
            b0 = a / (1.0 + a);
            b2 = -b0;
            a1 = -2.0 * c / (1.0 + a);
            a2 = (1.0 - a) / (1.0 + a);
        }
        double process(double x)
        {
            const double y = b0 * x + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
    };

    BiquadBP body1, body2, body3, sib;
    body1.set(430.0, 0.8, sr);
    body2.set(1500.0, 1.1, sr);
    body3.set(2900.0, 1.6, sr);
    sib.set(7000.0, 0.85, sr);

    uint64_t rngA = 0x1234567887654321ull;
    uint64_t rngB = 0x0F1E2D3C4B5A6978ull;
    auto uniform = [](uint64_t& s) {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        return ((s >> 11) / (double)(1ull << 53)) * 2.0 - 1.0;
    };

    const double burstStart = seconds - 0.17;
    const int blockSize = 512;
    for (int start = 0; start < totalSamples; start += blockSize)
    {
        const int n = std::min(blockSize, totalSamples - start);
        std::vector<float> inL((size_t)n), inR((size_t)n), outL, outR;
        for (int i = 0; i < n; ++i)
        {
            const double t = (double)(start + i) / sr;
            const double wa = uniform(rngA);
            const double wb = uniform(rngB);
            const double body = 2.0 * body1.process(wa)
                              + 1.6 * body2.process(wa)
                              + 1.1 * body3.process(wa);
            const double floorNoise = 0.07 * wa;
            const double env = std::clamp((t - burstStart) / 0.03, 0.0, 1.0);
            const double sibilant = sib.process(wb) * env;
            const double s = 0.65 * (0.55 * body + floorNoise + 1.05 * sibilant);
            inL[(size_t)i] = inR[(size_t)i] = (float)std::clamp(s, -1.0, 1.0);
        }
        processStereoBlock(proc, inL, inR, outL, outR);
    }
}

static void syncProcessorParams(EditController* controller, DeEsserProcessor& proc)
{
    for (int32 i = 0; i < controller->getParameterCount(); ++i)
    {
        ParameterInfo pi{};
        controller->getParameterInfo(i, pi);
        proc.setParam(pi.id, controller->getParamNormalized(pi.id));
    }
}

static double normOf(ParamID id, double value)
{
    switch (id)
    {
        case kFreqId:    return (value - kFreqMinHz) / (kFreqMaxHz - kFreqMinHz);
        case kBandId:    return (value - kBandMinQ) / (kBandMaxQ - kBandMinQ);
        case kThreshId:  return (value - kThreshMinDb) / (kThreshMaxDb - kThreshMinDb);
        case kRatioId:   return (value - kRatioMin) / (kRatioMax - kRatioMin);
        case kAttackId:  return (value - kAttackMinMs) / (kAttackMaxMs - kAttackMinMs);
        case kReleaseId: return (value - kReleaseMinMs) / (kReleaseMaxMs - kReleaseMinMs);
        case kMakeupId:  return value / kMakeupMaxDb;
        default:         return 0.0;
    }
}

int main(int argc, char** argv)
{
    @autoreleasepool
    {
        NSString* outDir = (argc > 1)
            ? [NSString stringWithUTF8String:argv[1]]
            : [[NSFileManager defaultManager] currentDirectoryPath];
        BOOL isDir = NO;
        if (![[NSFileManager defaultManager] fileExistsAtPath:outDir isDirectory:&isDir] || !isDir)
        {
            std::printf("FAIL: output directory does not exist: %s\n", [outDir UTF8String]);
            return 1;
        }

        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];

        DeEsserController* controller = new DeEsserController();
        check(controller->initialize(nullptr) == kResultTrue, "controller->initialize");
        check(controller->getParameterCount() == 9, "controller exposes 9 parameters");
        bool defaultsOk = true;
        for (int32 i = 0; i < controller->getParameterCount(); ++i)
        {
            ParameterInfo info{};
            controller->getParameterInfo(i, info);
            const double norm = controller->getParamNormalized(info.id);
            if (info.defaultNormalizedValue < 0.0 || info.defaultNormalizedValue > 1.0 ||
                std::fabs(info.defaultNormalizedValue - norm) > 1.0e-6)
                defaultsOk = false;
        }
        check(defaultsOk, "all parameter defaults are valid and applied");

        IPlugView* plugView = controller->createView("editor");
        check(plugView != nullptr, "createView(\"editor\") returns a view");
        if (!plugView)
            return 1;

        ViewRect vr{};
        check(plugView->getSize(&vr) == kResultTrue &&
              vr.right == Theme::EditorWidth && vr.bottom == Theme::EditorHeight &&
              vr.right == 560 && vr.bottom == 480,
              "editor size is 560 x 480");
        check(plugView->isPlatformTypeSupported(kPlatformTypeNSView) == kResultTrue,
              "editor supports NSView platform");

        const NSRect frame = NSMakeRect(0, 0, Theme::EditorWidth, Theme::EditorHeight);
        NSWindow* window = [[NSWindow alloc] initWithContentRect:frame
                                                       styleMask:NSWindowStyleMaskBorderless
                                                         backing:NSBackingStoreBuffered
                                                           defer:NO];
        [window setReleasedWhenClosed:NO];
        NSView* host = [[NSView alloc] initWithFrame:frame];
        [host setWantsLayer:YES];
        [window setContentView:host];

        check(plugView->attached((__bridge void*)host, kPlatformTypeNSView) == kResultTrue,
              "view attaches to a native parent view");
        check(host.subviews.count == 1, "root editor view was added to the parent");
        NSView* root = host.subviews.firstObject;
        pump(0.15);

        NSMutableArray<NSView*>* all = [NSMutableArray array];
        collectSubviews(root, all);
        std::printf("INFO: %lu subviews in the editor\n", (unsigned long)all.count);

        NSView* freqSliderV = findByTag(all, (NSInteger)kFreqId, [NSSlider class]);
        NSView* freqFieldV  = findByTag(all, (NSInteger)kFreqId, [NSTextField class]);
        NSView* ratioSliderV = findByTag(all, (NSInteger)kRatioId, [NSSlider class]);
        NSView* ratioFieldV  = findByTag(all, (NSInteger)kRatioId, [NSTextField class]);
        NSView* modeToggle = findByTag(all, (NSInteger)kModeId, [NSView class]);
        NSView* bypassV = findByTag(all, (NSInteger)kBypassId, [NSButton class]);
        ZDAnalyzerView* bandV = (ZDAnalyzerView*)findByClassContains(all, @"ZDAnalyzerView");
        NSView* grMeterV = findByClassContains(all, @"ZDGRMeterView");

        // Mode toggle also has tag kModeId; findByTag(..., NSView) might
        // return a text field or toggle depending on order, so resolve it
        // explicitly as "not a cell-based control".
        modeToggle = nil;
        for (NSView* v in all)
        {
            if ([v tag] == (NSInteger)kModeId && ![v isKindOfClass:[NSSlider class]] &&
                ![v isKindOfClass:[NSTextField class]] && ![v isKindOfClass:[NSButton class]])
            {
                modeToggle = v;
                break;
            }
        }
        NSView* grValueV = nil;
        for (NSView* v in all)
        {
            if ([v isKindOfClass:[NSTextField class]] && [[v accessibilityLabel] containsString:@"Gain reduction"])
                grValueV = v;
        }

        check(freqSliderV != nil && freqFieldV != nil && ratioSliderV != nil && ratioFieldV != nil,
              "sliders and value fields exist for Frequency and Ratio");
        check(modeToggle != nil, "mode toggle exists");
        check(bypassV != nil, "bypass button exists");
        check(bandV != nil, "sibilance analyzer view exists");
        check(grMeterV != nil && grValueV != nil, "gain-reduction meter and readout exist");
        if (!freqSliderV || !freqFieldV || !ratioSliderV || !ratioFieldV || !modeToggle ||
            !bypassV || !bandV || !grMeterV || !grValueV)
            return 1;

        NSSlider* freqSlider = (NSSlider*)freqSliderV;
        NSTextField* freqField = (NSTextField*)freqFieldV;
        NSSlider* ratioSlider = (NSSlider*)ratioSliderV;
        NSTextField* ratioField = (NSTextField*)ratioFieldV;
        NSButton* bypassButton = (NSButton*)bypassV;
        NSTextField* grValue = (NSTextField*)grValueV;

        // ---- Initial sync: documented defaults ---------------------------
        check(fabs(freqSlider.doubleValue - kFreqDefaultHz) < 0.5, "Frequency slider starts at 5 kHz");
        check([freqField.stringValue isEqualToString:@"5.00 kHz"], "Frequency readout starts at 5.00 kHz");
        check(fabs(ratioSlider.doubleValue - kRatioDefault) < 0.01, "Ratio slider starts at 4:1");
        check([ratioField.stringValue isEqualToString:@"4.0 : 1"], "Ratio readout starts at 4.0 : 1");
        check([[modeToggle valueForKey:@"selectedSegment"] integerValue] == 1, "Mode starts at Parallel");
        check(bypassButton.state == NSControlStateValueOff, "Bypass starts off");
        check([grValue.stringValue isEqualToString:@"0.0 dB"], "GR readout starts at 0.0 dB");

        NSString* initialPath = [outDir stringByAppendingPathComponent:@"ui_preview.png"];
        check(writeSnapshot(root, initialPath), "initial UI snapshot written");

        // ---- Host automation -> UI ---------------------------------------
        setNormalized(controller, kFreqId, normOf(kFreqId, 7000.0));
        setNormalized(controller, kBandId, normOf(kBandId, 2.2));
        setNormalized(controller, kThreshId, normOf(kThreshId, -18.0));
        setNormalized(controller, kRatioId, normOf(kRatioId, 6.0));
        setNormalized(controller, kAttackId, normOf(kAttackId, 2.0));
        setNormalized(controller, kReleaseId, normOf(kReleaseId, 150.0));
        setNormalized(controller, kMakeupId, normOf(kMakeupId, 2.5));
        setNormalized(controller, kModeId, 0.0); // Full
        grMeterDb().store(-8.4f, std::memory_order_relaxed);
        pump(0.15);

        check(fabs(freqSlider.doubleValue - 7000.0) < 0.5, "host automation moves Frequency slider to 7 kHz");
        check([freqField.stringValue isEqualToString:@"7.00 kHz"], "host automation updates Frequency readout");
        check(fabs(ratioSlider.doubleValue - 6.0) < 0.01, "host automation moves Ratio slider to 6:1");
        check([ratioField.stringValue isEqualToString:@"6.0 : 1"], "host automation updates Ratio readout");
        check([[modeToggle valueForKey:@"selectedSegment"] integerValue] == 0, "host automation switches Mode to Full");
        check([grValue.stringValue isEqualToString:@"-8.4 dB"], "GR readout follows the meter atomic");
        id bandA11y = [bandV accessibilityValue];
        check([bandA11y isKindOfClass:[NSString class]] &&
              [bandA11y containsString:@"7.00 kilohertz"] &&
              [bandA11y containsString:@"Q 2.20"],
              "band visualiser follows Frequency and Bandwidth");

        NSString* automatedPath = [outDir stringByAppendingPathComponent:@"ui_preview_full.png"];
        check(writeSnapshot(root, automatedPath), "automated UI snapshot written");

        // ---- Slider -> controller ----------------------------------------
        [freqSlider setDoubleValue:8000.0];
        [freqSlider sendAction:freqSlider.action to:freqSlider.target];
        check(fabs(controller->getParamNormalized(kFreqId) - normOf(kFreqId, 8000.0)) < 1.0e-5,
              "moving Frequency slider writes the controller parameter");
        check([freqField.stringValue isEqualToString:@"8.00 kHz"], "Frequency readout follows its slider");

        // ---- Typed value -> controller -----------------------------------
        id delegate = freqField.delegate;
        check(delegate != nil, "value field has the editor as delegate");
        [freqField setStringValue:@"7.5 kHz"];
        [delegate controlTextDidEndEditing:
            [NSNotification notificationWithName:NSControlTextDidEndEditingNotification object:freqField]];
        check(fabs(controller->getParamNormalized(kFreqId) - normOf(kFreqId, 7500.0)) < 1.0e-5,
              "typed \"7.5 kHz\" commits 7.5 kHz to the controller");
        check([freqField.stringValue isEqualToString:@"7.50 kHz"], "typed value is normalised in the readout");
        check(fabs(freqSlider.doubleValue - 7500.0) < 0.5, "typed value moves the slider");

        [ratioField setStringValue:@"4:1"];
        [delegate controlTextDidEndEditing:
            [NSNotification notificationWithName:NSControlTextDidEndEditingNotification object:ratioField]];
        check(fabs(controller->getParamNormalized(kRatioId) - normOf(kRatioId, 4.0)) < 1.0e-5,
              "typed \"4:1\" commits Ratio 4:1");
        check([ratioField.stringValue isEqualToString:@"4.0 : 1"], "typed Ratio is formatted in the readout");

        // Invalid text reverts to the committed value.
        [freqField setStringValue:@"not a frequency"];
        [delegate controlTextDidEndEditing:
            [NSNotification notificationWithName:NSControlTextDidEndEditingNotification object:freqField]];
        check([freqField.stringValue isEqualToString:@"7.50 kHz"], "invalid typed text reverts to the current value");
        check(fabs(controller->getParamNormalized(kFreqId) - normOf(kFreqId, 7500.0)) < 1.0e-5,
              "invalid typed text leaves the parameter unchanged");

        // Out-of-range input clamps.
        [ratioField setStringValue:@"99:1"];
        [delegate controlTextDidEndEditing:
            [NSNotification notificationWithName:NSControlTextDidEndEditingNotification object:ratioField]];
        check(fabs(controller->getParamNormalized(kRatioId) - 1.0f) < 1.0e-5,
              "out-of-range typed Ratio clamps to 10:1");
        check([ratioField.stringValue isEqualToString:@"10.0 : 1"], "clamped Ratio is shown in the readout");

        // ---- Bypass button -> controller ---------------------------------
        [bypassButton performClick:nil];
        check(fabs(controller->getParamNormalized(kBypassId) - 1.0f) < 1.0e-5, "Bypass click sets bypass=on");
        check(bypassButton.state == NSControlStateValueOn, "Bypass button reflects on state");
        check([bypassButton.title isEqualToString:@"BYPASSED"], "Bypass button caption changes");
        check(fabs(bandV.alphaValue - Theme::AnalyzerBypassedAlpha) < 0.01, "analyzer card dims while bypassed");
        check(fabs(grMeterV.alphaValue - Theme::MeterBypassedAlpha) < 0.01, "GR meter dims while bypassed");
        NSString* bypassedPath = [outDir stringByAppendingPathComponent:@"ui_preview_bypassed.png"];
        check(writeSnapshot(root, bypassedPath), "bypassed UI snapshot written");
        [bypassButton performClick:nil];
        check(fabs(controller->getParamNormalized(kBypassId) - 0.0f) < 1.0e-5, "second Bypass click clears bypass");
        check(fabs(bandV.alphaValue - 1.0) < 0.01, "analyzer card restores after bypass");
        check(fabs(grMeterV.alphaValue - 1.0) < 0.01, "GR meter restores after bypass");

        // ---- Mode toggle -> controller (synthetic click on the right half) --
        const NSPoint localPoint = NSMakePoint(modeToggle.bounds.size.width * 0.75, modeToggle.bounds.size.height / 2.0);
        const NSPoint windowPoint = [modeToggle convertPoint:localPoint toView:nil];
        NSEvent* click = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                            location:windowPoint
                                       modifierFlags:0
                                           timestamp:0
                                        windowNumber:window.windowNumber
                                             context:nil
                                         eventNumber:0
                                          clickCount:1
                                            pressure:1.0];
        [modeToggle mouseDown:click];
        check(fabs(controller->getParamNormalized(kModeId) - 1.0f) < 1.0e-5,
              "clicking Parallel in the Mode toggle writes mode=1");
        check([[modeToggle valueForKey:@"selectedSegment"] integerValue] == 1, "Mode toggle shows Parallel");
        const NSPoint leftPoint = NSMakePoint(modeToggle.bounds.size.width * 0.25, modeToggle.bounds.size.height / 2.0);
        NSEvent* clickLeft = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                                location:[modeToggle convertPoint:leftPoint toView:nil]
                                           modifierFlags:0
                                               timestamp:0
                                            windowNumber:window.windowNumber
                                                 context:nil
                                             eventNumber:0
                                              clickCount:1
                                                pressure:1.0];
        [modeToggle mouseDown:clickLeft];
        check(fabs(controller->getParamNormalized(kModeId) - 0.0f) < 1.0e-5,
              "clicking Full in the Mode toggle writes mode=0");
        check([[modeToggle valueForKey:@"selectedSegment"] integerValue] == 0, "Mode toggle shows Full");

        // ---- Live spectrum analyzer: processor -> tap -> FFT -> UI -------
        setNormalized(controller, kFreqId, normOf(kFreqId, 7500.0));
        setNormalized(controller, kBandId, normOf(kBandId, 2.5));
        setNormalized(controller, kThreshId, normOf(kThreshId, -18.0));
        setNormalized(controller, kRatioId, normOf(kRatioId, 6.0));
        setNormalized(controller, kAttackId, normOf(kAttackId, 5.0));
        setNormalized(controller, kReleaseId, normOf(kReleaseId, 150.0));
        setNormalized(controller, kMakeupId, 0.0);
        setNormalized(controller, kModeId, 1.0); // Parallel
        setNormalized(controller, kBypassId, 0.0);
        pump(0.08);

        check([bandV spectrumReady] == NO, "analyzer is empty before any audio arrives");
        check([[bandV accessibilityValue] containsString:@"no signal"],
              "analyzer announces no signal before audio");

        DeEsserProcessor proc;
        check(proc.initialize(nullptr) == kResultTrue, "processor->initialize for analyzer feed");
        ProcessSetup ps{};
        ps.processMode = kRealtime;
        ps.symbolicSampleSize = kSample32;
        ps.maxSamplesPerBlock = 512;
        ps.sampleRate = 48000.0;
        check(proc.setupProcessing(ps) == kResultTrue, "processor setupProcessing for analyzer feed");
        syncProcessorParams(controller, proc);
        IConnectionPoint* controllerPeer = static_cast<IConnectionPoint*>(controller);
        check(proc.connect(controllerPeer) == kResultTrue, "processor connects to the controller peer");
        proc.setActive(true);
        proc.setProcessing(true);
        check(proc.getLatencySamples() == 0, "analyzer tap leaves latency at 0 samples");
        check(proc.getTailSamples() == kNoTail, "analyzer tap leaves tail at kNoTail");

        // Deterministic tones: verifies the FFT calibration and that the
        // analyzer shows sibilant reduction only inside the detector band.
        feedAnalyzerSignal(proc, 0.24); // > 8192-sample FFT window
        pump(0.05);                     // one UI refresh (30 Hz)

        const float in7k = [bandV inputDbAtFrequency:7500.0f];
        const float out7k = [bandV outputDbAtFrequency:7500.0f];
        const float in220 = [bandV inputDbAtFrequency:220.0f];
        const float out220 = [bandV outputDbAtFrequency:220.0f];
        const float in1400 = [bandV inputDbAtFrequency:1400.0f];
        const float out1400 = [bandV outputDbAtFrequency:1400.0f];
        std::printf("INFO: analyzer tones 7.5k in %.1f out %.1f dB; 220 in %.1f out %.1f dB; "
                    "1.4k in %.1f out %.1f dB\n",
                    in7k, out7k, in220, out220, in1400, out1400);

        check([bandV spectrumReady], "analyzer shows a live spectrum after audio arrives");
        check([[bandV accessibilityValue] containsString:@"live spectrum"],
              "analyzer announces a live spectrum");
        check(in7k > -25.0f && fabsf(in7k + 1.9f) < 2.0f,
              "analyzer input peak at 7.5 kHz reads near -1.9 dBFS");
        check(out7k < in7k - 4.0f, "analyzer shows 7.5 kHz reduced on the output curve");
        check(in220 > -30.0f && fabsf(out220 - in220) < 1.0f,
              "parallel mode: analyzer leaves 220 Hz untouched");
        check(in1400 > -32.0f && fabsf(out1400 - in1400) < 1.0f,
              "parallel mode: analyzer leaves 1.4 kHz untouched");

        // Showcase: voice-like broadband signal with a sibilant burst around
        // 7 kHz. In Parallel mode only the band is cut, so the amber gap
        // between input and output sits under the highlighted detector zone.
        setNormalized(controller, kFreqId, normOf(kFreqId, 7000.0));
        setNormalized(controller, kBandId, normOf(kBandId, 2.0));
        setNormalized(controller, kThreshId, normOf(kThreshId, -32.0));
        setNormalized(controller, kRatioId, normOf(kRatioId, 8.0));
        setNormalized(controller, kAttackId, normOf(kAttackId, 3.0));
        setNormalized(controller, kReleaseId, normOf(kReleaseId, 100.0));
        syncProcessorParams(controller, proc);
        pump(0.04);

        feedShowcaseSignal(proc, 0.40);
        pump(0.05);
        const float showIn7k = [bandV inputDbAtFrequency:7000.0f];
        const float showOut7k = [bandV outputDbAtFrequency:7000.0f];
        const float showIn500 = [bandV inputDbAtFrequency:500.0f];
        const float showOut500 = [bandV outputDbAtFrequency:500.0f];
        const float showIn1500 = [bandV inputDbAtFrequency:1500.0f];
        const float showOut1500 = [bandV outputDbAtFrequency:1500.0f];
        std::printf("INFO: analyzer showcase parallel 7k in %.1f out %.1f dB; 500 in %.1f out %.1f dB; "
                    "1.5k in %.1f out %.1f dB; GR %.1f dB\n",
                    showIn7k, showOut7k, showIn500, showOut500, showIn1500, showOut1500,
                    grMeterDb().load());
        check(showIn7k > -45.0f, "showcase sibilant band is present in the input spectrum");
        check(showOut7k < showIn7k - 5.0f, "parallel showcase: amber gap opens at the sibilant band");
        check(fabsf(showOut500 - showIn500) < 1.5f, "parallel showcase: 500 Hz body untouched");
        check(fabsf(showOut1500 - showIn1500) < 1.5f, "parallel showcase: 1.5 kHz body untouched");

        NSString* analyzerPath = [outDir stringByAppendingPathComponent:@"ui_preview_analyzer.png"];
        check(writeSnapshot(root, analyzerPath), "parallel-mode analyzer snapshot written");

        // Full mode: the same sibilant burst ducks the whole signal, so the
        // amber gap now spans the entire spectrum.
        setNormalized(controller, kModeId, 0.0);
        syncProcessorParams(controller, proc);
        feedShowcaseSignal(proc, 0.40);
        pump(0.05);
        const float fullIn500 = [bandV inputDbAtFrequency:500.0f];
        const float fullOut500 = [bandV outputDbAtFrequency:500.0f];
        const float fullIn7k = [bandV inputDbAtFrequency:7000.0f];
        const float fullOut7k = [bandV outputDbAtFrequency:7000.0f];
        std::printf("INFO: analyzer showcase full 500 in %.1f out %.1f dB; 7k in %.1f out %.1f dB; GR %.1f dB\n",
                    fullIn500, fullOut500, fullIn7k, fullOut7k, grMeterDb().load());
        check([bandV spectrumReady], "full-mode analyzer stays live");
        check(fullOut500 < fullIn500 - 3.0f, "full showcase: low frequencies reduced too");
        check(fullOut7k < fullIn7k - 3.0f, "full showcase: sibilant band reduced");
        NSString* analyzerFullPath = [outDir stringByAppendingPathComponent:@"ui_preview_analyzer_full.png"];
        check(writeSnapshot(root, analyzerFullPath), "full-mode analyzer snapshot written");

        // Bypass: the analyzer keeps metering but input and output coincide,
        // so no amber removed-energy gap is shown.
        setNormalized(controller, kBypassId, 1.0);
        syncProcessorParams(controller, proc);
        pump(0.04);
        feedShowcaseSignal(proc, 0.40);
        pump(0.05);
        const float bypIn7k = [bandV inputDbAtFrequency:7000.0f];
        const float bypOut7k = [bandV outputDbAtFrequency:7000.0f];
        std::printf("INFO: analyzer bypass 7k in %.1f out %.1f dB\n", bypIn7k, bypOut7k);
        check(fabsf(bypOut7k - bypIn7k) < 0.5f, "bypass: analyzer shows no removed energy");
        check(fabs(bandV.alphaValue - Theme::AnalyzerBypassedAlpha) < 0.01,
              "bypass: analyzer card is dimmed");
        setNormalized(controller, kBypassId, 0.0);
        syncProcessorParams(controller, proc);

        // Idle: after audio stops the spectrum holds briefly, then relaxes
        // to "no signal" instead of freezing on screen forever.
        pump(1.6);
        check([bandV spectrumReady] == NO, "analyzer decays to empty when audio stops");
        check([[bandV accessibilityValue] containsString:@"no signal"],
              "analyzer returns to no signal after audio stops");

        proc.setActive(false);
        proc.setProcessing(false);
        check(proc.disconnect(controllerPeer) == kResultTrue, "processor disconnects from the controller peer");
        proc.terminate();

        // ---- Detach cleanly ----------------------------------------------
        plugView->removed();
        check(host.subviews.count == 0, "view detaches cleanly");
        plugView->release();
        controller->terminate();
        controller->release();
        [window orderOut:nil];
        [window close];

        if (gFailures == 0)
            std::printf("\nALL UI TESTS PASSED\n");
        else
            std::printf("\n%d UI TEST(S) FAILED\n", gFailures);
        return gFailures == 0 ? 0 : 1;
    }
}
