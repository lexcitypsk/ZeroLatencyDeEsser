#import <Cocoa/Cocoa.h>
#include "DeEsserView.h"
#include "DeEsserAnalyzer.h"
#include "DeEsserAnalyzerView.h"
#include "DeEsserIDs.h"
#include "DeEsserTheme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace Steinberg::Vst::DeEsser;

//------------------------------------------------------------------------
// Small helpers
//------------------------------------------------------------------------
static NSColor* ZDColor(Theme::Color c)
{
    return [NSColor colorWithSRGBRed:c.r green:c.g blue:c.b alpha:c.a];
}

static NSColor* ZDColorA(Theme::Color c, CGFloat alpha)
{
    return [NSColor colorWithSRGBRed:c.r green:c.g blue:c.b alpha:alpha];
}

static NSFont* ZDFont(CGFloat size, NSFontWeight weight)
{
    return [NSFont systemFontOfSize:size weight:weight];
}

// A non-editable, non-selectable label. `kern` adds the tracked, all-caps look
// used for section labels; pass 0 for plain labels.
static NSTextField* ZDMakeLabel(NSRect frame, NSString* text, CGFloat size,
                                NSFontWeight weight, NSColor* color, CGFloat kern)
{
    NSTextField* field = [[NSTextField alloc] initWithFrame:frame];
    [field setBezeled:NO];
    [field setDrawsBackground:NO];
    [field setEditable:NO];
    [field setSelectable:NO];
    [field setFocusRingType:NSFocusRingTypeNone];

    NSMutableParagraphStyle* style = [[NSMutableParagraphStyle alloc] init];
    [style setLineBreakMode:NSLineBreakByClipping];
    NSDictionary* attrs = @{
        NSFontAttributeName: ZDFont(size, weight),
        NSForegroundColorAttributeName: color,
        NSKernAttributeName: @(kern),
        NSParagraphStyleAttributeName: style
    };
    [field setAttributedStringValue:[[NSAttributedString alloc] initWithString:text attributes:attrs]];
    return field;
}

static CGFloat ZDLabelWidth(NSTextField* label)
{
    return ceil([label.attributedStringValue size].width);
}

// Parameter range helpers, shared with the processor constants.
static double ZDMinForParam(ParamID id)
{
    switch (id)
    {
        case kFreqId:    return kFreqMinHz;
        case kBandId:    return kBandMinQ;
        case kThreshId:  return kThreshMinDb;
        case kRatioId:   return kRatioMin;
        case kAttackId:  return kAttackMinMs;
        case kReleaseId: return kReleaseMinMs;
        case kMakeupId:  return 0.0;
        default:         return 0.0;
    }
}

static double ZDMaxForParam(ParamID id)
{
    switch (id)
    {
        case kFreqId:    return kFreqMaxHz;
        case kBandId:    return kBandMaxQ;
        case kThreshId:  return kThreshMaxDb;
        case kRatioId:   return kRatioMax;
        case kAttackId:  return kAttackMaxMs;
        case kReleaseId: return kReleaseMaxMs;
        case kMakeupId:  return kMakeupMaxDb;
        default:         return 1.0;
    }
}

static NSString* ZDFormatValue(ParamID id, double value)
{
    switch (id)
    {
        case kFreqId:
            return [NSString stringWithFormat:@"%.2f kHz", value / 1000.0];
        case kBandId:
            return [NSString stringWithFormat:@"%.2f Q", value];
        case kThreshId:
            return [NSString stringWithFormat:@"%.1f dB", value];
        case kRatioId:
            return [NSString stringWithFormat:@"%.1f : 1", value];
        case kAttackId:
            return (value < 9.995)
                ? [NSString stringWithFormat:@"%.2f ms", value]
                : [NSString stringWithFormat:@"%.1f ms", value];
        case kReleaseId:
            return [NSString stringWithFormat:@"%.1f ms", value];
        case kMakeupId:
            return [NSString stringWithFormat:@"%.1f dB", value];
        default:
            return @"";
    }
}

// Parse values typed into the numeric fields. Accepts a plain number or a
// number with the parameter's unit ("5 kHz", "5000 Hz", "4:1", "80 ms", ...),
// and a comma as decimal separator.
static BOOL ZDParseValue(ParamID id, NSString* text, double* outValue)
{
    if (!text)
        return NO;

    NSMutableString* s = [NSMutableString stringWithString:text];
    [s replaceOccurrencesOfString:@"\u2212" withString:@"-" options:0 range:NSMakeRange(0, s.length)];
    [s replaceOccurrencesOfString:@"," withString:@"." options:0 range:NSMakeRange(0, s.length)];

    // Drop all whitespace so "4 : 1", "5 kHz" and "5000Hz" normalise alike.
    NSArray<NSString*>* parts = [s componentsSeparatedByCharactersInSet:
        [NSCharacterSet whitespaceAndNewlineCharacterSet]];
    NSString* cleaned = [[parts componentsJoinedByString:@""] lowercaseString];
    if ([cleaned length] == 0)
        return NO;

    NSScanner* scanner = [NSScanner scannerWithString:cleaned];
    [scanner setCaseSensitive:NO];
    [scanner setLocale:[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"]];

    double value = 0.0;
    if (![scanner scanDouble:&value])
        return NO;

    NSString* rest = [cleaned substringFromIndex:[scanner scanLocation]];
    BOOL ok = YES;

    switch (id)
    {
        case kFreqId:
            if ([rest isEqualToString:@""] || [rest isEqualToString:@"hz"])
            {
                // Hz as typed
            }
            else if ([rest isEqualToString:@"k"] || [rest isEqualToString:@"khz"])
            {
                value *= 1000.0;
            }
            else
            {
                ok = NO;
            }
            break;

        case kBandId:
            ok = [rest isEqualToString:@""] || [rest isEqualToString:@"q"];
            break;

        case kRatioId:
            ok = [rest isEqualToString:@""] || [rest isEqualToString:@":1"] ||
                 [rest isEqualToString:@"x"];
            break;

        case kThreshId:
        case kMakeupId:
            ok = [rest isEqualToString:@""] || [rest isEqualToString:@"db"];
            break;

        case kAttackId:
        case kReleaseId:
            ok = [rest isEqualToString:@""] || [rest isEqualToString:@"ms"];
            break;

        default:
            ok = NO;
            break;
    }

    if (!ok || !std::isfinite(value))
        return NO;

    if (outValue)
        *outValue = value;
    return YES;
}

//------------------------------------------------------------------------
// Sibilance analyzer card
//
// Shows the detector band (bell curve + highlighted zone) together with a
// live log-frequency spectrum of input and output. Amber fills mark where
// the output sits below the input, i.e. the energy removed by the de-esser.
// All FFT work happens here on the UI thread, fed by the lock-free audio
// tap; the audio callback never waits for the display.
//------------------------------------------------------------------------
namespace {

constexpr int kFftSize = 8192;
constexpr int kSpecCols = 164;
constexpr float kSpecMinDb = -60.0f;
constexpr float kSpecFloorDb = -80.0f;
constexpr float kSpecTopPad = 5.0f;
constexpr int kSpecHoldTicks = 9; // ~0.3 s hold before an idle curve decays

// In-place radix-2 FFT (re/im, power-of-two n).
void ZDFft(float* re, float* im, int n)
{
    for (int i = 1, j = 0; i < n; ++i)
    {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
        {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }

    const double kPi = 3.14159265358979323846;
    for (int len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * kPi / (double)len;
        const float wRe = (float)std::cos(ang);
        const float wIm = (float)std::sin(ang);
        const int half = len >> 1;
        for (int i = 0; i < n; i += len)
        {
            float curRe = 1.0f;
            float curIm = 0.0f;
            for (int j = 0; j < half; ++j)
            {
                const float uRe = re[i + j];
                const float uIm = im[i + j];
                const float vRe = re[i + j + half] * curRe - im[i + j + half] * curIm;
                const float vIm = re[i + j + half] * curIm + im[i + j + half] * curRe;
                re[i + j] = uRe + vRe;
                im[i + j] = uIm + vIm;
                re[i + j + half] = uRe - vRe;
                im[i + j + half] = uIm - vIm;

                const float nextRe = curRe * wRe - curIm * wIm;
                curIm = curRe * wIm + curIm * wRe;
                curRe = nextRe;
            }
        }
    }
}

} // namespace

@implementation ZDAnalyzerView
{
    float _freqHz;
    float _bandQ;
    AnalyzerTap* _tap;
    AnalyzerTap::Frame _history[kFftSize];
    uint32_t _historyCount;
    float _inDb[kSpecCols];
    float _outDb[kSpecCols];
    BOOL _spectrumReady;
    int _idleTicks;
}

@synthesize freqHz = _freqHz;
@synthesize bandQ = _bandQ;

- (instancetype)initWithFrame:(NSRect)frame tap:(AnalyzerTap*)tap
{
    self = [super initWithFrame:frame];
    if (self)
    {
        _freqHz = kFreqDefaultHz;
        _bandQ = kBandDefaultQ;
        _tap = tap;
        _historyCount = 0;
        _spectrumReady = NO;
        _idleTicks = 0;
        for (int i = 0; i < kSpecCols; ++i)
        {
            _inDb[i] = kSpecFloorDb;
            _outDb[i] = kSpecFloorDb;
        }

        [self setAccessibilityElement:YES];
        [self setAccessibilityRole:NSAccessibilityImageRole];
        [self setAccessibilityLabel:@"Sibilance analyzer"];
        [self setAccessibilityHelp:
            @"Live input and output spectrum. Amber marks sibilance removed by the de-esser; "
            @"the highlighted bell is the detector band."];
        [self setToolTip:
            @"Live spectrum — blue: input · white: output · amber: removed by the de-esser · "
            @"bell: detector band"];
    }
    return self;
}

- (BOOL)spectrumReady { return _spectrumReady; }
- (BOOL)isFlipped { return YES; }

- (id)accessibilityValue
{
    return [NSString stringWithFormat:@"%.2f kilohertz, Q %.2f, %@",
                                      _freqHz / 1000.0f, _bandQ,
                                      _spectrumReady ? @"live spectrum" : @"no signal"];
}

- (void)setFreqHz:(float)value
{
    if (fabsf(_freqHz - value) < 0.01f)
        return;
    _freqHz = value;
    [self setNeedsDisplay:YES];
    NSAccessibilityPostNotification(self, NSAccessibilityValueChangedNotification);
}

- (void)setBandQ:(float)value
{
    if (fabsf(_bandQ - value) < 0.001f)
        return;
    _bandQ = value;
    [self setNeedsDisplay:YES];
    NSAccessibilityPostNotification(self, NSAccessibilityValueChangedNotification);
}

static CGFloat ZDFreqToX(double f, double fMin, double fMax, CGFloat x, CGFloat w)
{
    const double t = (std::log(f) - std::log(fMin)) / (std::log(fMax) - std::log(fMin));
    return x + (CGFloat)t * w;
}

// -3 dB edges of the constant-peak band-pass: |H(f)| = 1/sqrt(2) at the
// solutions of x - 1/x = ±1/Q, i.e. xHi = (1/Q + sqrt(1/Q² + 4)) / 2.
static void ZDBandEdges(double f0, double q, double* fLo, double* fHi)
{
    const double invQ = 1.0 / std::max(q, 0.01);
    const double xHi = 0.5 * (invQ + std::sqrt(invQ * invQ + 4.0));
    *fHi = f0 * xHi;
    *fLo = f0 / xHi;
}

static double ZDBandMagnitude(double f, double f0, double q)
{
    const double xr = f / f0;
    const double r = xr / q;
    return r / std::sqrt((1.0 - xr * xr) * (1.0 - xr * xr) + r * r);
}

- (void)appendFrames:(const AnalyzerTap::Frame*)frames count:(uint32_t)count
{
    if (count >= (uint32_t)kFftSize)
    {
        std::memcpy(_history, frames + (count - kFftSize), sizeof(AnalyzerTap::Frame) * kFftSize);
        _historyCount = kFftSize;
        return;
    }

    const uint32_t keep = MIN(_historyCount, (uint32_t)kFftSize - count);
    if (keep > 0 && keep != _historyCount)
        std::memmove(_history, _history + (_historyCount - keep), sizeof(AnalyzerTap::Frame) * keep);
    std::memcpy(_history + keep, frames, sizeof(AnalyzerTap::Frame) * count);
    _historyCount = keep + count;
}

- (void)computeSpectrum
{
    const float sr = (_tap && _tap->sampleRate() > 1000.0f) ? _tap->sampleRate() : 48000.0f;
    static const std::array<float, kFftSize> window = []() {
        std::array<float, kFftSize> w{};
        const double kPi = 3.14159265358979323846;
        for (int i = 0; i < kFftSize; ++i)
            w[i] = (float)(0.5 - 0.5 * std::cos(2.0 * kPi * i / kFftSize));
        return w;
    }();

    float inRe[kFftSize], inIm[kFftSize], outRe[kFftSize], outIm[kFftSize];
    for (int i = 0; i < kFftSize; ++i)
    {
        inRe[i] = _history[i].in * window[i];
        outRe[i] = _history[i].out * window[i];
        inIm[i] = 0.0f;
        outIm[i] = 0.0f;
    }
    ZDFft(inRe, inIm, kFftSize);
    ZDFft(outRe, outIm, kFftSize);

    // Coherent gain of a Hann window is 0.5, so a sine of amplitude A gives
    // |X[k]| = A * N / 4 and amplitude = 4 * |X[k]| / N reads A (0 dBFS = 1).
    const double ratio = Theme::GraphMaxHz / Theme::GraphMinHz;
    const double binHz = sr / (double)kFftSize;
    const int maxBin = kFftSize / 2 - 1;

    for (int c = 0; c < kSpecCols; ++c)
    {
        const double t0 = (double)c / (double)kSpecCols;
        const double t1 = (double)(c + 1) / (double)kSpecCols;
        const double fLo = Theme::GraphMinHz * std::pow(ratio, t0);
        const double fHi = Theme::GraphMinHz * std::pow(ratio, t1);

        int kLo = std::max(1, (int)std::ceil(fLo / binHz - 0.5));
        int kHi = std::min(maxBin, (int)std::floor(fHi / binHz + 0.5));
        if (kHi < kLo)
        {
            const int k = std::clamp((int)std::llround(0.5 * (fLo + fHi) / binHz), 1, maxBin);
            kLo = kHi = k;
        }

        float peakIn = kSpecFloorDb;
        float peakOut = kSpecFloorDb;
        for (int k = kLo; k <= kHi; ++k)
        {
            const float magIn = 4.0f * std::sqrt(inRe[k] * inRe[k] + inIm[k] * inIm[k]) / (float)kFftSize;
            const float magOut = 4.0f * std::sqrt(outRe[k] * outRe[k] + outIm[k] * outIm[k]) / (float)kFftSize;
            const float dbIn = std::max(kSpecFloorDb, 20.0f * std::log10(std::max(magIn, 1.0e-5f)));
            const float dbOut = std::max(kSpecFloorDb, 20.0f * std::log10(std::max(magOut, 1.0e-5f)));
            if (dbIn > peakIn)
                peakIn = dbIn;
            if (dbOut > peakOut)
                peakOut = dbOut;
        }

        // Instant rise, eased fall: the curve jumps to a new peak at once
        // and relaxes smoothly, so the display never lags behind the audio.
        const float prevIn = _inDb[c];
        _inDb[c] = (peakIn > prevIn) ? peakIn : prevIn + (peakIn - prevIn) * 0.30f;
        const float prevOut = _outDb[c];
        _outDb[c] = (peakOut > prevOut) ? peakOut : prevOut + (peakOut - prevOut) * 0.30f;
    }
}

- (void)refreshAnalyzer
{
    BOOL changed = NO;

    if (_tap && _tap->takeClearRequest())
    {
        _historyCount = 0;
        _spectrumReady = NO;
        for (int i = 0; i < kSpecCols; ++i)
        {
            _inDb[i] = kSpecFloorDb;
            _outDb[i] = kSpecFloorDb;
        }
        changed = YES;
    }

    uint32_t newFrames = 0;
    if (_tap)
    {
        AnalyzerTap::Frame tmp[2048];
        for (;;)
        {
            const uint32_t n = _tap->read(tmp, 2048);
            if (n == 0)
                break;
            [self appendFrames:tmp count:n];
            newFrames += n;
            if (n < 2048)
                break;
        }
    }

    if (newFrames > 0)
    {
        _idleTicks = 0;
        if (_historyCount >= (uint32_t)kFftSize)
        {
            [self computeSpectrum];
            _spectrumReady = YES;
            changed = YES;
        }
    }
    else if (_spectrumReady)
    {
        // No audio arriving (transport stopped or tap idle): hold the last
        // picture briefly, then let it settle towards the floor so a paused
        // transport does not leave a frozen spectrum on screen.
        if (++_idleTicks > kSpecHoldTicks)
        {
            BOOL any = NO;
            for (int i = 0; i < kSpecCols; ++i)
            {
                _inDb[i] = std::max(kSpecFloorDb, _inDb[i] - 2.5f);
                _outDb[i] = std::max(kSpecFloorDb, _outDb[i] - 2.5f);
                if (_inDb[i] > kSpecFloorDb || _outDb[i] > kSpecFloorDb)
                    any = YES;
            }
            if (!any)
                _spectrumReady = NO;
            changed = YES;
        }
    }

    if (changed)
        [self setNeedsDisplay:YES];
}

- (int)columnForFrequency:(float)hz
{
    const double fMin = Theme::GraphMinHz;
    const double fMax = Theme::GraphMaxHz;
    const double clamped = std::clamp((double)hz, fMin, fMax);
    const double t = (std::log(clamped) - std::log(fMin)) / (std::log(fMax) - std::log(fMin));
    return std::clamp((int)(t * kSpecCols), 0, kSpecCols - 1);
}

- (float)inputDbAtFrequency:(float)hz
{
    if (!_spectrumReady)
        return -200.0f;
    return _inDb[[self columnForFrequency:hz]];
}

- (float)outputDbAtFrequency:(float)hz
{
    if (!_spectrumReady)
        return -200.0f;
    return _outDb[[self columnForFrequency:hz]];
}

- (CGFloat)yForDb:(float)db plotTop:(CGFloat)plotTop baseline:(CGFloat)baselineY
{
    const float t = std::clamp((db - kSpecMinDb) / (0.0f - kSpecMinDb), 0.0f, 1.0f);
    return baselineY - (CGFloat)t * (baselineY - plotTop);
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    const NSRect bounds = self.bounds;
    const CGFloat W = bounds.size.width;
    const CGFloat H = bounds.size.height;
    (void)H;

    // Card
    NSBezierPath* card = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(bounds, 0.5, 0.5)
                                                         xRadius:Theme::CardRadius
                                                         yRadius:Theme::CardRadius];
    [ZDColor(Theme::Card) setFill];
    [card fill];
    [ZDColor(Theme::CardBorder) setStroke];
    [card setLineWidth:1.0];
    [card stroke];

    // Graph geometry
    const CGFloat gx = Theme::GraphInsetX;
    const CGFloat gy = Theme::GraphInsetTop;
    const CGFloat gw = W - 2.0 * Theme::GraphInsetX;
    const CGFloat gh = Theme::GraphHeight;
    const CGFloat baselineY = gy + gh;
    const CGFloat plotTop = gy + kSpecTopPad;
    const double fMin = Theme::GraphMinHz;
    const double fMax = Theme::GraphMaxHz;
    const double f0 = std::max((double)_freqHz, 1.0);
    const double q = std::max((double)_bandQ, 0.01);

    // Detector-band zone: -3 dB edges of the band-pass, tinted behind the
    // spectrum so the area the de-esser listens to is always visible.
    double fLo = 0.0, fHi = 0.0;
    ZDBandEdges(f0, q, &fLo, &fHi);
    const CGFloat xBandLo = std::clamp(ZDFreqToX(fLo, fMin, fMax, gx, gw), gx, gx + gw);
    const CGFloat xBandHi = std::clamp(ZDFreqToX(fHi, fMin, fMax, gx, gw), gx, gx + gw);
    if (xBandHi - xBandLo >= 1.0)
    {
        // NSRectFill copies pixels (ignoring alpha), so composite explicitly.
        [ZDColor(Theme::BandZoneFill) setFill];
        NSRectFillUsingOperation(NSMakeRect(xBandLo, gy, xBandHi - xBandLo, gh), NSCompositingOperationSourceOver);
        [ZDColor(Theme::BandZoneEdge) setFill];
        NSRectFillUsingOperation(NSMakeRect(xBandLo, gy, 1.0, gh), NSCompositingOperationSourceOver);
        NSRectFillUsingOperation(NSMakeRect(xBandHi - 1.0, gy, 1.0, gh), NSCompositingOperationSourceOver);
    }

    // Frequency grid + tick labels (100 Hz – 20 kHz log axis)
    NSArray<NSNumber*>* ticks = @[@100, @1000, @2000, @4000, @8000, @16000];
    NSArray<NSString*>* tickLabels = @[@"100", @"1k", @"2k", @"4k", @"8k", @"16k"];
    NSMutableParagraphStyle* centerStyle = [[NSMutableParagraphStyle alloc] init];
    [centerStyle setAlignment:NSTextAlignmentCenter];
    NSDictionary* tickAttrs = @{
        NSFontAttributeName: ZDFont(Theme::TickSize, NSFontWeightMedium),
        NSForegroundColorAttributeName: ZDColor(Theme::TextSubtle),
        NSParagraphStyleAttributeName: centerStyle
    };
    for (NSUInteger i = 0; i < ticks.count; ++i)
    {
        const CGFloat x = ZDFreqToX(std::clamp([ticks[i] doubleValue], fMin, fMax), fMin, fMax, gx, gw);
        [ZDColor(Theme::GraphGrid) setFill];
        NSRectFillUsingOperation(NSMakeRect(x, gy, 1.0, gh), NSCompositingOperationSourceOver);
        [tickLabels[i] drawInRect:NSMakeRect(x - 20.0, baselineY + 4.0, 40.0, 11.0)
                   withAttributes:tickAttrs];
    }

    // Level grid (-24 / -48 dBFS) and baseline
    [ZDColor(Theme::GraphGrid) setFill];
    for (float db = -24.0f; db > kSpecMinDb; db -= 24.0f)
    {
        const CGFloat y = [self yForDb:db plotTop:plotTop baseline:baselineY];
        NSRectFillUsingOperation(NSMakeRect(gx, y, gw, 1.0), NSCompositingOperationSourceOver);
    }
    [ZDColor(Theme::GraphAxis) setFill];
    NSRectFillUsingOperation(NSMakeRect(gx, baselineY, gw, 1.0), NSCompositingOperationSourceOver);

    // Live spectrum
    if (_spectrumReady)
    {
        const CGFloat dx = gw / (CGFloat)kSpecCols;
        CGFloat xs[kSpecCols];
        CGFloat yIn[kSpecCols];
        CGFloat yOut[kSpecCols];
        for (int c = 0; c < kSpecCols; ++c)
        {
            xs[c] = gx + ((CGFloat)c + 0.5f) * dx;
            yIn[c] = [self yForDb:_inDb[c] plotTop:plotTop baseline:baselineY];
            yOut[c] = [self yForDb:_outDb[c] plotTop:plotTop baseline:baselineY];
        }

        // Input spectrum: soft blue fill under the curve.
        NSBezierPath* inArea = [NSBezierPath bezierPath];
        [inArea moveToPoint:NSMakePoint(gx, baselineY)];
        for (int c = 0; c < kSpecCols; ++c)
            [inArea lineToPoint:NSMakePoint(xs[c], yIn[c])];
        [inArea lineToPoint:NSMakePoint(gx + gw, baselineY)];
        [inArea closePath];

        [NSGraphicsContext saveGraphicsState];
        [inArea addClip];
        NSGradient* fillGradient = [[NSGradient alloc] initWithColors:@[
            ZDColor(Theme::SpectrumFillTop),
            ZDColor(Theme::SpectrumFillBottom)
        ]];
        [fillGradient drawInRect:NSMakeRect(gx, plotTop, gw, baselineY - plotTop) angle:-90.0];
        [NSGraphicsContext restoreGraphicsState];

        // Removed energy: where the output is below the input, fill the gap
        // between the two curves with warm amber. Each contiguous run is
        // drawn as one polygon that tapers to the input line half a column
        // outside its ends, so even a single narrow peak gets a visible
        // wedge instead of vanishing between column centres.
        NSColor* cutColor = ZDColor(Theme::CutFill);
        BOOL isCut[kSpecCols];
        for (int k = 0; k < kSpecCols; ++k)
        {
            const float cut = _inDb[k] - _outDb[k];
            // Flipped view: higher level means smaller y, so the output is
            // below the input on screen when yOut > yIn.
            isCut[k] = (cut > 0.3f && _inDb[k] > kSpecFloorDb + 2.0f && yOut[k] - yIn[k] >= 0.75f);
        }
        int c = 0;
        while (c < kSpecCols)
        {
            if (!isCut[c])
            {
                ++c;
                continue;
            }
            const int start = c;
            while (c < kSpecCols && isCut[c])
                ++c;
            const int end = c - 1;

            const CGFloat xL = xs[start] - dx * 0.5;
            const CGFloat xR = xs[end] + dx * 0.5;
            const CGFloat yL = (start > 0) ? 0.5 * (yIn[start] + yIn[start - 1]) : yIn[start];
            const CGFloat yR = (end + 1 < kSpecCols) ? 0.5 * (yIn[end] + yIn[end + 1]) : yIn[end];

            NSBezierPath* cutPath = [NSBezierPath bezierPath];
            [cutPath moveToPoint:NSMakePoint(xL, yL)];
            for (int k = start; k <= end; ++k)
                [cutPath lineToPoint:NSMakePoint(xs[k], yIn[k])];
            [cutPath lineToPoint:NSMakePoint(xR, yR)];
            for (int k = end; k >= start; --k)
                [cutPath lineToPoint:NSMakePoint(xs[k], yOut[k])];
            [cutPath closePath];
            [cutColor setFill];
            [cutPath fill];
        }

        // Input line (blue) and output line (white) on top.
        NSBezierPath* inLine = [NSBezierPath bezierPath];
        NSBezierPath* outLine = [NSBezierPath bezierPath];
        for (int k = 0; k < kSpecCols; ++k)
        {
            const NSPoint pin = NSMakePoint(xs[k], yIn[k]);
            const NSPoint pout = NSMakePoint(xs[k], yOut[k]);
            if (k == 0)
            {
                [inLine moveToPoint:pin];
                [outLine moveToPoint:pout];
            }
            else
            {
                [inLine lineToPoint:pin];
                [outLine lineToPoint:pout];
            }
        }
        [ZDColor(Theme::SpectrumLine) setStroke];
        [inLine setLineWidth:1.7];
        [inLine setLineJoinStyle:NSLineJoinStyleRound];
        [inLine setLineCapStyle:NSLineCapStyleRound];
        [inLine stroke];

        [ZDColor(Theme::SpectrumOutLine) setStroke];
        [outLine setLineWidth:1.35];
        [outLine setLineJoinStyle:NSLineJoinStyleRound];
        [outLine setLineCapStyle:NSLineCapStyleRound];
        [outLine stroke];
    }

    // Detector-band response curve (bell) over the live spectrum.
    NSBezierPath* curve = [NSBezierPath bezierPath];
    const int steps = 220;
    for (int i = 0; i <= steps; ++i)
    {
        const double t = (double)i / (double)steps;
        const double f = fMin * std::pow(fMax / fMin, t);
        const double mag = ZDBandMagnitude(f, f0, q);
        const CGFloat px = gx + (CGFloat)t * gw;
        const CGFloat py = baselineY - (CGFloat)mag * (baselineY - plotTop);
        if (i == 0)
            [curve moveToPoint:NSMakePoint(px, py)];
        else
            [curve lineToPoint:NSMakePoint(px, py)];
    }
    [ZDColorA(Theme::Accent, 0.95) setStroke];
    [curve setLineWidth:1.6];
    [curve setLineJoinStyle:NSLineJoinStyleRound];
    [curve setLineCapStyle:NSLineCapStyleRound];
    [curve stroke];

    // Center marker at the band peak
    const CGFloat x0 = ZDFreqToX(f0, fMin, fMax, gx, gw);
    [ZDColorA(Theme::Accent, 0.16) setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x0 - 7.0, plotTop - 7.0, 14.0, 14.0)] fill];
    [ZDColor(Theme::GraphMarker) setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x0 - 2.5, plotTop - 2.5, 5.0, 5.0)] fill];

    // Title
    NSDictionary* titleAttrs = @{
        NSFontAttributeName: ZDFont(Theme::LabelSize, NSFontWeightSemibold),
        NSForegroundColorAttributeName: ZDColor(Theme::TextMuted),
        NSKernAttributeName: @(0.7)
    };
    [@"SIBILANCE ANALYZER" drawAtPoint:NSMakePoint(14.0, 10.0) withAttributes:titleAttrs];

    // Legend (right-aligned before the live summary)
    NSDictionary* legendAttrs = @{
        NSFontAttributeName: ZDFont(8.5, NSFontWeightSemibold),
        NSForegroundColorAttributeName: ZDColor(Theme::TextMuted),
        NSKernAttributeName: @(0.5)
    };
    NSArray<NSString*>* legendLabels = @[@"IN", @"OUT", @"CUT"];
    NSArray<NSColor*>* legendDots = @[
        ZDColor(Theme::SpectrumLine), ZDColor(Theme::SpectrumOutLine), ZDColor(Theme::CutDot)
    ];
    const CGFloat dotSize = 5.0;
    const CGFloat dotTextGap = 3.5;
    const CGFloat itemGap = 11.0;
    CGFloat itemWidths[3];
    CGFloat legendWidth = 0.0;
    for (int i = 0; i < 3; ++i)
    {
        itemWidths[i] = dotSize + dotTextGap + ceil([legendLabels[(NSUInteger)i] sizeWithAttributes:legendAttrs].width);
        legendWidth += itemWidths[i] + (i > 0 ? itemGap : 0.0);
    }
    const CGFloat legendRight = W - 14.0 - 132.0;
    CGFloat lx = legendRight - legendWidth;
    const CGFloat rowCenterY = 16.5;
    for (int i = 0; i < 3; ++i)
    {
        NSRect dotRect = NSMakeRect(lx, rowCenterY - dotSize / 2.0, dotSize, dotSize);
        NSBezierPath* dot = [NSBezierPath bezierPathWithOvalInRect:dotRect];
        [legendDots[(NSUInteger)i] setFill];
        [dot fill];

        const NSSize ts = [legendLabels[(NSUInteger)i] sizeWithAttributes:legendAttrs];
        [legendLabels[(NSUInteger)i] drawAtPoint:NSMakePoint(lx + dotSize + dotTextGap, rowCenterY - ts.height / 2.0)
                                   withAttributes:legendAttrs];
        lx += itemWidths[i] + itemGap;
    }

    // Live summary on the right
    NSMutableParagraphStyle* rightStyle = [[NSMutableParagraphStyle alloc] init];
    [rightStyle setAlignment:NSTextAlignmentRight];
    NSDictionary* summaryAttrs = @{
        NSFontAttributeName: ZDFont(Theme::ValueSize, NSFontWeightMedium),
        NSForegroundColorAttributeName: ZDColor(Theme::TextPrimary),
        NSParagraphStyleAttributeName: rightStyle
    };
    NSString* summary = [NSString stringWithFormat:@"%.2f kHz  ·  Q %.2f", _freqHz / 1000.0f, _bandQ];
    [summary drawInRect:NSMakeRect(W - 14.0 - 126.0, 9.0, 126.0, 15.0) withAttributes:summaryAttrs];
}

@end

//------------------------------------------------------------------------
// Gain-reduction meter: 0 to -30 dB, green → amber → red
//------------------------------------------------------------------------
@interface ZDGRMeterView : NSView
@property (nonatomic, assign) float grDb;
@end

@implementation ZDGRMeterView
{
    float _grDb;
}

@synthesize grDb = _grDb;

- (BOOL)isFlipped { return YES; }

- (void)setGrDb:(float)value
{
    if (fabsf(_grDb - value) < 0.004f)
        return;
    _grDb = value;
    [self setNeedsDisplay:YES];
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    const NSRect bounds = self.bounds;
    const CGFloat radius = Theme::MeterRadius;

    NSBezierPath* background = [NSBezierPath bezierPathWithRoundedRect:bounds xRadius:radius yRadius:radius];
    [ZDColor(Theme::MeterBackground) setFill];
    [background fill];

    const CGFloat scaleDb = Theme::MeterScaleDb;
    CGFloat amount = -_grDb / scaleDb;
    amount = MAX(0.0, MIN(1.0, amount));

    const NSRect inner = NSInsetRect(bounds, 2.0, 2.0);
    if (amount > 0.002)
    {
        NSRect bar = inner;
        bar.size.width *= amount;

        NSBezierPath* clipPath = [NSBezierPath bezierPathWithRoundedRect:bar xRadius:2.5 yRadius:2.5];
        [NSGraphicsContext saveGraphicsState];
        [clipPath addClip];

        // The gradient spans the whole rail, so the colour at the bar's tip
        // reflects the actual amount of reduction.
        static const CGFloat locations[] = {0.0, 0.35, 0.70, 1.0};
        NSGradient* gradient = [[NSGradient alloc] initWithColors:@[
            ZDColor(Theme::MeterGreen),
            ZDColor(Theme::MeterGreen),
            ZDColor(Theme::MeterAmber),
            ZDColor(Theme::MeterRed)
        ] atLocations:locations colorSpace:[NSColorSpace sRGBColorSpace]];
        [gradient drawInRect:inner angle:0.0];
        [NSGraphicsContext restoreGraphicsState];
    }

    // Scale ticks every 6 dB
    [ZDColor(Theme::MeterTick) setFill];
    for (int db = 6; db < (int)scaleDb; db += 6)
    {
        const CGFloat x = bounds.size.width * ((CGFloat)db / scaleDb);
        NSRectFill(NSMakeRect(x, 3.0, 1.0, bounds.size.height - 6.0));
    }

    // Border
    [ZDColor(Theme::MeterBorder) setStroke];
    [background setLineWidth:1.0];
    [background stroke];
}

@end

//------------------------------------------------------------------------
// Editable numeric value field: a click turns it into a text field so an
// exact value can be typed. Return commits, Escape cancels, clicking
// elsewhere commits.
//------------------------------------------------------------------------
@interface ZDValueField : NSTextField
@end

@implementation ZDValueField

- (void)mouseDown:(NSEvent*)event
{
    if ([self currentEditor])
    {
        [super mouseDown:event];
        return;
    }

    [self setEditable:YES];
    [self setSelectable:YES];
    [self setDrawsBackground:YES];
    [self setBackgroundColor:ZDColor(Theme::FieldEditFill)];
    [self setFocusRingType:NSFocusRingTypeNone];

    if ([[self window] makeFirstResponder:self])
    {
        // Preselect the old value so typing replaces it.
        NSText* editor = [self currentEditor];
        [editor selectAll:nil];
    }
}

@end

//------------------------------------------------------------------------
// Slider with keyboard support: click it once, then the arrow keys nudge
// the value by 1% of its range (up/right = more, down/left = less).
//------------------------------------------------------------------------
@interface ZDArrowSlider : NSSlider
@end

@implementation ZDArrowSlider

- (BOOL)acceptsFirstResponder { return YES; }

- (void)mouseDown:(NSEvent*)event
{
    [[self window] makeFirstResponder:self];
    [super mouseDown:event];
}

- (void)keyDown:(NSEvent*)event
{
    NSString* key = [event charactersIgnoringModifiers];
    if ([key length] == 1)
    {
        const unichar c = [key characterAtIndex:0];
        double fraction = 0.0;
        if (c == NSUpArrowFunctionKey || c == NSRightArrowFunctionKey)
            fraction = 0.01;
        else if (c == NSDownArrowFunctionKey || c == NSLeftArrowFunctionKey)
            fraction = -0.01;

        if (fraction != 0.0)
        {
            const double range = [self maxValue] - [self minValue];
            double value = [self doubleValue] + fraction * range;
            value = MIN(MAX(value, [self minValue]), [self maxValue]);
            [self setDoubleValue:value];
            [self sendAction:[self action] to:[self target]];
            return;
        }
    }
    [super keyDown:event];
}

@end

//------------------------------------------------------------------------
// Full / Parallel mode toggle (custom two-segment pill)
//------------------------------------------------------------------------
@interface ZDModeToggle : NSView
@property (nonatomic, assign) NSInteger selectedSegment;
@property (nonatomic, weak) id target;
@property (nonatomic, assign) SEL action;
@end

@implementation ZDModeToggle
{
    NSInteger _selectedSegment;
}

@synthesize selectedSegment = _selectedSegment;

- (instancetype)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self)
    {
        _selectedSegment = 1; // Parallel (matches the processor default)
        [self setAccessibilityElement:YES];
        [self setAccessibilityRole:NSAccessibilityRadioGroupRole];
        [self setAccessibilityLabel:@"Mode"];
    }
    return self;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (NSInteger)tag { return (NSInteger)kModeId; }

- (BOOL)becomeFirstResponder
{
    [self setNeedsDisplay:YES];
    return YES;
}

- (BOOL)resignFirstResponder
{
    [self setNeedsDisplay:YES];
    return YES;
}

- (void)setSelectedSegment:(NSInteger)value
{
    value = (value >= 1) ? 1 : 0;
    if (value == _selectedSegment)
        return;
    _selectedSegment = value;
    [self setNeedsDisplay:YES];
    NSAccessibilityPostNotification(self, NSAccessibilityValueChangedNotification);
}

- (id)accessibilityValue
{
    return (_selectedSegment == 0) ? @"Full" : @"Parallel";
}

- (BOOL)accessibilityPerformPress
{
    [self selectSegment:1 - _selectedSegment notify:YES];
    return YES;
}

- (void)selectSegment:(NSInteger)segment notify:(BOOL)notify
{
    segment = (segment >= 1) ? 1 : 0;
    const BOOL changed = (segment != _selectedSegment);
    [self setSelectedSegment:segment];
    if (changed && notify && _target && _action)
        [NSApp sendAction:_action to:_target from:self];
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    const NSRect b = self.bounds;

    NSBezierPath* background = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(b, 0.5, 0.5)
                                                               xRadius:6.5 yRadius:6.5];
    [ZDColor(Theme::ToggleBackground) setFill];
    [background fill];
    [ZDColor(Theme::ToggleBorder) setStroke];
    [background setLineWidth:1.0];
    [background stroke];

    const CGFloat pad = 3.0;
    const CGFloat segW = (b.size.width - 2.0 * pad) / 2.0;
    const NSRect selectedRect = NSMakeRect(pad + _selectedSegment * segW, pad,
                                           segW, b.size.height - 2.0 * pad);
    NSBezierPath* selected = [NSBezierPath bezierPathWithRoundedRect:selectedRect
                                                             xRadius:5.0 yRadius:5.0];
    [ZDColor(Theme::Accent) setFill];
    [selected fill];

    NSArray<NSString*>* titles = @[@"FULL", @"PARALLEL"];
    for (NSInteger i = 0; i < 2; ++i)
    {
        NSMutableParagraphStyle* style = [[NSMutableParagraphStyle alloc] init];
        [style setAlignment:NSTextAlignmentCenter];
        NSDictionary* attrs = @{
            NSFontAttributeName: ZDFont(Theme::ToggleSize, NSFontWeightSemibold),
            NSForegroundColorAttributeName:
                (i == _selectedSegment) ? ZDColor(Theme::TextPrimary) : ZDColor(Theme::TextMuted),
            NSKernAttributeName: @(0.6),
            NSParagraphStyleAttributeName: style
        };
        const NSSize textSize = [titles[(NSUInteger)i] sizeWithAttributes:attrs];
        const NSRect textRect = NSMakeRect(pad + i * segW,
                                           (b.size.height - textSize.height) / 2.0 - 0.5,
                                           segW, textSize.height);
        [titles[(NSUInteger)i] drawInRect:textRect withAttributes:attrs];
    }

    if ([[self window] firstResponder] == self)
    {
        NSBezierPath* ring = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(b, 1.0, 1.0)
                                                             xRadius:6.0 yRadius:6.0];
        [ZDColorA(Theme::Accent, 0.55) setStroke];
        [ring setLineWidth:1.5];
        [ring stroke];
    }
}

- (void)mouseDown:(NSEvent*)event
{
    [[self window] makeFirstResponder:self];
    const NSPoint p = [self convertPoint:[event locationInWindow] fromView:nil];
    const NSInteger segment = (p.x >= self.bounds.size.width / 2.0) ? 1 : 0;
    [self selectSegment:segment notify:YES];
}

- (void)keyDown:(NSEvent*)event
{
    NSString* key = [event charactersIgnoringModifiers];
    if ([key length] == 1)
    {
        const unichar c = [key characterAtIndex:0];
        if (c == ' ' || c == NSLeftArrowFunctionKey || c == NSRightArrowFunctionKey)
        {
            [self selectSegment:1 - _selectedSegment notify:YES];
            return;
        }
    }
    [super keyDown:event];
}

@end

//------------------------------------------------------------------------
// Bypass button: custom-drawn pill so it matches the dark palette. Uses the
// NSButton cell for click / keyboard / accessibility behaviour, but paints
// itself: outlined card when inactive, accent-filled when bypassed.
//------------------------------------------------------------------------
@interface ZDPillButton : NSButton
@end

@implementation ZDPillButton

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }

- (BOOL)becomeFirstResponder
{
    [self setNeedsDisplay:YES];
    return YES;
}

- (BOOL)resignFirstResponder
{
    [self setNeedsDisplay:YES];
    return YES;
}

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    const NSRect b = self.bounds;
    const BOOL active = (self.state == NSControlStateValueOn);
    const NSRect pillRect = NSInsetRect(b, 0.75, 0.75);
    NSBezierPath* pill = [NSBezierPath bezierPathWithRoundedRect:pillRect
                                                          xRadius:Theme::BypassRadius
                                                          yRadius:Theme::BypassRadius];

    NSColor* fill = active ? ZDColor(Theme::Accent) : ZDColor(Theme::Card);
    if ([self.cell isHighlighted])
        fill = [fill blendedColorWithFraction:(active ? 0.16 : 0.10) ofColor:[NSColor whiteColor]];
    [fill setFill];
    [pill fill];

    NSColor* border = active
        ? ZDColorA(Theme::TextPrimary, 0.24)
        : ZDColorA(Theme::TextPrimary, 0.16);
    [border setStroke];
    [pill setLineWidth:1.0];
    [pill stroke];

    NSString* title = self.title ?: @"BYPASS";
    NSMutableParagraphStyle* style = [[NSMutableParagraphStyle alloc] init];
    [style setAlignment:NSTextAlignmentCenter];
    NSDictionary* attrs = @{
        NSFontAttributeName: ZDFont(Theme::ToggleSize + 0.5, NSFontWeightSemibold),
        NSForegroundColorAttributeName: ZDColor(Theme::TextPrimary),
        NSKernAttributeName: @(0.8),
        NSParagraphStyleAttributeName: style
    };
    const NSSize textSize = [title sizeWithAttributes:attrs];
    const NSRect textRect = NSMakeRect(0.0, (b.size.height - textSize.height) / 2.0 - 0.5,
                                       b.size.width, textSize.height);
    [title drawInRect:textRect withAttributes:attrs];

    if ([[self window] firstResponder] == self)
    {
        NSBezierPath* ring = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(b, 1.0, 1.0)
                                                             xRadius:Theme::BypassRadius
                                                             yRadius:Theme::BypassRadius];
        [ZDColorA(Theme::Accent, 0.55) setStroke];
        [ring setLineWidth:1.5];
        [ring stroke];
    }
}

@end

//------------------------------------------------------------------------
// Main editor view
//------------------------------------------------------------------------
@interface DeEsserMainView : NSView <NSTextFieldDelegate>
{
    EditController* controller;
    NSTimer* refreshTimer;
    NSMutableDictionary<NSNumber*, ZDArrowSlider*>* sliders;
    NSMutableDictionary<NSNumber*, ZDValueField*>* fields;
    ZDAnalyzerView* analyzerView;
    ZDModeToggle* modeToggle;
    NSButton* bypassButton;
    ZDGRMeterView* grMeter;
    NSTextField* grValue;
    BOOL bypassUIValid;
    BOOL lastBypassed;
}
- (id)initWithFrame:(NSRect)frame controller:(EditController*)c;
@end

@implementation DeEsserMainView

- (id)initWithFrame:(NSRect)frame controller:(EditController*)c
{
    self = [super initWithFrame:frame];
    if (self)
    {
        controller = c;
        sliders = [NSMutableDictionary dictionary];
        fields = [NSMutableDictionary dictionary];
        bypassUIValid = NO;
        lastBypassed = NO;

        [self setWantsLayer:YES];
        self.layer.backgroundColor = [ZDColor(Theme::Background) CGColor];

        // ---- Header ------------------------------------------------------
        NSTextField* title = ZDMakeLabel(NSMakeRect(Theme::TitleX, Theme::TitleY, 260, Theme::TitleHeight),
                                         @"ZERO-LATENCY DE-ESSER",
                                         Theme::TitleSize, NSFontWeightSemibold,
                                         ZDColor(Theme::TextPrimary), 0.7);
        [self addSubview:title];

        NSTextField* credit = ZDMakeLabel(NSMakeRect(Theme::TitleX + ZDLabelWidth(title) + Theme::CreditGap,
                                                     Theme::TitleY, 96, Theme::CreditHeight),
                                          @"by CDXXXVI",
                                          Theme::CreditSize, NSFontWeightMedium,
                                          ZDColor(Theme::TextMuted), 0.0);
        [self addSubview:credit];

        NSTextField* subtitle = ZDMakeLabel(NSMakeRect(Theme::SubtitleX, Theme::SubtitleY,
                                                       Theme::SubtitleWidth, Theme::SubtitleHeight),
                                            @"SIBILANCE CONTROL  ·  0 SAMPLES LATENCY",
                                            Theme::SubtitleSize, NSFontWeightMedium,
                                            ZDColor(Theme::TextSubtle), 0.6);
        [self addSubview:subtitle];

        // Bypass
        bypassButton = [[ZDPillButton alloc] initWithFrame:NSMakeRect(Theme::BypassX, Theme::BypassY,
                                                                      Theme::BypassWidth, Theme::BypassHeight)];
        [bypassButton setButtonType:NSButtonTypePushOnPushOff];
        [bypassButton setBordered:NO];
        [bypassButton setTitle:@"BYPASS"];
        [bypassButton setFocusRingType:NSFocusRingTypeNone];
        [bypassButton setTag:kBypassId];
        [bypassButton setTarget:self];
        [bypassButton setAction:@selector(onBypass:)];
        [bypassButton setToolTip:@"Bypass processing and pass the dry signal"];
        [bypassButton setAccessibilityLabel:@"Bypass"];
        [self addSubview:bypassButton];

        // ---- Sibilance analyzer card ------------------------------------
        // The view reaches the controller's lock-free audio tap through the
        // same private peer interface the processor uses.
        AnalyzerTap* tap = nullptr;
        IAnalyzerPeer* peer = nullptr;
        if (controller &&
            controller->queryInterface(kAnalyzerPeerIID, (void**)&peer) == kResultTrue &&
            peer)
        {
            tap = peer->getAnalyzerTap();
            peer->releasePeer();
        }
        analyzerView = [[ZDAnalyzerView alloc] initWithFrame:NSMakeRect(Theme::CardX, Theme::CardY,
                                                                        Theme::CardWidth, Theme::CardHeight)
                                                         tap:tap];
        [self addSubview:analyzerView];

        // ---- Controls: two columns, four rows ---------------------------
        [self addSliderForParam:kFreqId title:@"FREQUENCY"
                              x:Theme::ColLeftX labelY:Theme::Row1LabelY sliderY:Theme::Row1SliderY
                        tooltip:@"Center of the sibilance detection band (2–12 kHz)"];
        [self addSliderForParam:kBandId title:@"BANDWIDTH (Q)"
                              x:Theme::ColRightX labelY:Theme::Row1LabelY sliderY:Theme::Row1SliderY
                        tooltip:@"Width of the detection band as filter Q — higher = narrower"];

        [self addSliderForParam:kThreshId title:@"THRESHOLD"
                              x:Theme::ColLeftX labelY:Theme::Row2LabelY sliderY:Theme::Row2SliderY
                        tooltip:@"Band level where reduction starts (-60 to 0 dBFS)"];
        [self addSliderForParam:kRatioId title:@"RATIO"
                              x:Theme::ColRightX labelY:Theme::Row2LabelY sliderY:Theme::Row2SliderY
                        tooltip:@"How strongly sibilance above the threshold is reduced"];

        [self addSliderForParam:kAttackId title:@"ATTACK"
                              x:Theme::ColLeftX labelY:Theme::Row3LabelY sliderY:Theme::Row3SliderY
                        tooltip:@"How fast gain reduction starts (0.1–100 ms)"];
        [self addSliderForParam:kReleaseId title:@"RELEASE"
                              x:Theme::ColRightX labelY:Theme::Row3LabelY sliderY:Theme::Row3SliderY
                        tooltip:@"How fast the gain recovers (10–500 ms)"];

        [self addSliderForParam:kMakeupId title:@"MAKE-UP GAIN"
                              x:Theme::ColLeftX labelY:Theme::Row4LabelY sliderY:Theme::Row4SliderY
                        tooltip:@"Output gain after reduction (0–12 dB)"];

        // Mode toggle
        NSTextField* modeLabel = ZDMakeLabel(NSMakeRect(Theme::ColRightX, Theme::Row4LabelY,
                                                        Theme::ColWidth - Theme::ValueWidth, Theme::LabelHeight),
                                              @"MODE", Theme::LabelSize, NSFontWeightSemibold,
                                              ZDColor(Theme::TextMuted), 0.6);
        [self addSubview:modeLabel];

        modeToggle = [[ZDModeToggle alloc] initWithFrame:NSMakeRect(Theme::ColRightX, Theme::Row4SliderY,
                                                                    Theme::ColWidth, Theme::ToggleHeight)];
        [modeToggle setTarget:self];
        [modeToggle setAction:@selector(onMode:)];
        [modeToggle setToolTip:@"Full: reduce the whole signal · Parallel: reduce only the sibilant band"];
        [modeToggle setAccessibilityHelp:@"Full reduces the whole signal. Parallel reduces only the sibilant band."];
        [self addSubview:modeToggle];

        // ---- Gain reduction meter ---------------------------------------
        NSTextField* grLabel = ZDMakeLabel(NSMakeRect(Theme::MeterX, Theme::MeterLabelY, 220,
                                                      Theme::ValueHeight),
                                           @"GAIN REDUCTION",
                                           Theme::LabelSize, NSFontWeightSemibold,
                                           ZDColor(Theme::TextMuted), 0.6);
        [self addSubview:grLabel];

        grValue = [[NSTextField alloc] initWithFrame:NSMakeRect(Theme::MeterX + Theme::MeterWidth - 110,
                                                                Theme::MeterLabelY - 1, 110, 16)];
        [grValue setStringValue:@"0.0 dB"];
        [grValue setBezeled:NO];
        [grValue setDrawsBackground:NO];
        [grValue setEditable:NO];
        [grValue setSelectable:NO];
        [grValue setFont:ZDFont(Theme::ValueSize, NSFontWeightMedium)];
        [grValue setTextColor:ZDColor(Theme::TextPrimary)];
        [grValue setAlignment:NSTextAlignmentRight];
        [grValue setAccessibilityLabel:@"Gain reduction value"];
        [self addSubview:grValue];

        grMeter = [[ZDGRMeterView alloc] initWithFrame:NSMakeRect(Theme::MeterX, Theme::MeterY,
                                                                  Theme::MeterWidth, Theme::MeterHeight)];
        [grMeter setAccessibilityElement:YES];
        [grMeter setAccessibilityRole:NSAccessibilityLevelIndicatorRole];
        [grMeter setAccessibilityLabel:@"Gain reduction meter"];
        [self addSubview:grMeter];

        [self syncFromControllerForce:YES];
    }
    return self;
}

//------------------------------------------------------------------------
- (ZDArrowSlider*)addSliderForParam:(ParamID)param
                              title:(NSString*)title
                                  x:(CGFloat)x
                             labelY:(CGFloat)labelY
                            sliderY:(CGFloat)sliderY
                          tooltip:(NSString*)tooltip
{
    const CGFloat valueX = x + Theme::ColWidth - Theme::ValueWidth;

    NSTextField* label = ZDMakeLabel(NSMakeRect(x, labelY, Theme::ColWidth - Theme::ValueWidth - 8.0, Theme::LabelHeight),
                                     title, Theme::LabelSize, NSFontWeightSemibold,
                                     ZDColor(Theme::TextMuted), 0.6);
    [self addSubview:label];

    ZDValueField* field = [[ZDValueField alloc] initWithFrame:NSMakeRect(valueX, labelY, Theme::ValueWidth, Theme::ValueHeight)];
    [field setStringValue:ZDFormatValue(param, ZDMinForParam(param))];
    [field setBezeled:NO];
    [field setDrawsBackground:NO];
    [field setEditable:NO];
    [field setSelectable:NO];
    [field setFocusRingType:NSFocusRingTypeNone];
    [field setFont:ZDFont(Theme::ValueSize, NSFontWeightMedium)];
    [field setTextColor:ZDColor(Theme::TextPrimary)];
    [field setAlignment:NSTextAlignmentRight];
    [field setTag:(NSInteger)param];
    [field setDelegate:self];
    [field setToolTip:@"Click to type an exact value"];
    [field setAccessibilityLabel:[NSString stringWithFormat:@"%@ value, click to type", [title capitalizedString]]];
    [self addSubview:field];
    fields[@(param)] = field;

    ZDArrowSlider* slider = [[ZDArrowSlider alloc] initWithFrame:NSMakeRect(x, sliderY, Theme::ColWidth, Theme::SliderHeight)];
    [slider setMinValue:ZDMinForParam(param)];
    [slider setMaxValue:ZDMaxForParam(param)];
    [slider setDoubleValue:ZDMinForParam(param)];
    [slider setContinuous:YES];
    [slider setTag:(NSInteger)param];
    [slider setTarget:self];
    [slider setAction:@selector(onSlider:)];
    [slider setToolTip:tooltip];
    [slider setAccessibilityLabel:[title capitalizedString]];
    if ([slider respondsToSelector:@selector(setTrackFillColor:)])
        [slider setTrackFillColor:ZDColor(Theme::Accent)];
    [self addSubview:slider];
    sliders[@(param)] = slider;

    return slider;
}

//------------------------------------------------------------------------
- (BOOL)isFlipped { return YES; }

- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];
    if (self.window)
        [self startTimer];
    else
        [self stopTimer];
}

- (void)startTimer
{
    [self stopTimer];
    refreshTimer = [NSTimer timerWithTimeInterval:(1.0 / 30.0)
                                           target:self
                                         selector:@selector(refresh:)
                                         userInfo:nil
                                          repeats:YES];
    // Common modes so the meter keeps moving while a slider is dragged.
    [[NSRunLoop currentRunLoop] addTimer:refreshTimer forMode:NSRunLoopCommonModes];
}

- (void)stopTimer
{
    [refreshTimer invalidate];
    refreshTimer = nil;
}

- (void)dealloc
{
    [self stopTimer];
}

//------------------------------------------------------------------------
// Controller -> UI
//------------------------------------------------------------------------
- (double)valueForParam:(ParamID)param
{
    const double norm = controller
        ? std::clamp((double)controller->getParamNormalized(param), 0.0, 1.0)
        : 0.0;
    return ZDMinForParam(param) + (ZDMaxForParam(param) - ZDMinForParam(param)) * norm;
}

- (void)refreshParam:(ParamID)param force:(BOOL)force
{
    if (!controller)
        return;

    ZDArrowSlider* slider = sliders[@(param)];
    ZDValueField* field = fields[@(param)];
    if (!slider || !field)
        return;

    const double value = [self valueForParam:param];
    const double range = ZDMaxForParam(param) - ZDMinForParam(param);
    const double eps = range * 1.0e-4;
    const BOOL dragging = [slider isHighlighted];

    // Follow host automation, but don't fight the user while dragging.
    if (!dragging && (force || fabs([slider doubleValue] - value) > eps))
        [slider setDoubleValue:value];

    // Don't overwrite what the user is typing.
    if (!dragging && ![field currentEditor])
    {
        NSString* text = ZDFormatValue(param, value);
        if (force || ![[field stringValue] isEqualToString:text])
            [field setStringValue:text];
    }
}

- (void)applyBypassAppearance:(BOOL)bypassed
{
    if (bypassUIValid && bypassed == lastBypassed)
        return;

    bypassUIValid = YES;
    lastBypassed = bypassed;

    [bypassButton setState:(bypassed ? NSControlStateValueOn : NSControlStateValueOff)];
    [bypassButton setTitle:(bypassed ? @"BYPASSED" : @"BYPASS")];
    [bypassButton setAccessibilityLabel:(bypassed ? @"Bypass, on" : @"Bypass, off")];
    [bypassButton setNeedsDisplay:YES];

    // Dim the readouts while bypassed so the state is obvious at a glance.
    [grMeter setAlphaValue:(bypassed ? Theme::MeterBypassedAlpha : 1.0)];
    [grValue setAlphaValue:(bypassed ? 0.60 : 1.0)];
    [analyzerView setAlphaValue:(bypassed ? Theme::AnalyzerBypassedAlpha : 1.0)];
}

- (void)syncFromControllerForce:(BOOL)force
{
    if (!controller)
        return;

    static const ParamID kContinuousParams[] = {
        kFreqId, kBandId, kThreshId, kRatioId, kAttackId, kReleaseId, kMakeupId
    };
    for (ParamID id : kContinuousParams)
        [self refreshParam:id force:force];

    // Analyzer: detector band follows Frequency and Bandwidth, and the
    // spectrum is refreshed from the audio tap at the UI timer rate.
    [analyzerView setFreqHz:(float)[self valueForParam:kFreqId]];
    [analyzerView setBandQ:(float)[self valueForParam:kBandId]];
    [analyzerView refreshAnalyzer];

    // Mode
    const NSInteger modeSegment = (controller->getParamNormalized(kModeId) >= 0.5) ? 1 : 0;
    if (modeToggle.selectedSegment != modeSegment)
        [modeToggle setSelectedSegment:modeSegment];

    // Bypass
    [self applyBypassAppearance:(controller->getParamNormalized(kBypassId) >= 0.5)];

    // Gain reduction meter
    float grDb = DeEsser::grMeterDb().load(std::memory_order_relaxed);
    if (grDb > 0.0f)
        grDb = 0.0f;
    if (grDb < -60.0f)
        grDb = -60.0f;
    [grMeter setGrDb:grDb];

    NSString* grText = (grDb < -0.05f)
        ? [NSString stringWithFormat:@"%.1f dB", grDb]
        : @"0.0 dB";
    if (![[grValue stringValue] isEqualToString:grText])
        [grValue setStringValue:grText];
}

- (void)refresh:(NSTimer*)timer
{
    (void)timer;
    [self syncFromControllerForce:NO];
}

//------------------------------------------------------------------------
// UI -> controller
//------------------------------------------------------------------------
- (void)pushParam:(ParamID)param normalized:(float)norm
{
    if (!controller)
        return;
    norm = std::clamp(norm, 0.0f, 1.0f);
    controller->beginEdit(param);
    controller->setParamNormalized(param, norm);
    controller->performEdit(param, norm);
    controller->endEdit(param);
}

- (void)updateAnalyzerBand
{
    [analyzerView setFreqHz:(float)[self valueForParam:kFreqId]];
    [analyzerView setBandQ:(float)[self valueForParam:kBandId]];
}

- (void)onSlider:(id)sender
{
    ZDArrowSlider* slider = (ZDArrowSlider*)sender;
    const ParamID param = (ParamID)[slider tag];
    const double minValue = ZDMinForParam(param);
    const double maxValue = ZDMaxForParam(param);
    const double value = std::clamp([slider doubleValue], minValue, maxValue);
    const float norm = (float)((value - minValue) / (maxValue - minValue));

    [self pushParam:param normalized:norm];

    ZDValueField* field = fields[@(param)];
    if (field && ![field currentEditor])
        [field setStringValue:ZDFormatValue(param, value)];

    if (param == kFreqId || param == kBandId)
        [self updateAnalyzerBand];
}

- (void)onMode:(id)sender
{
    (void)sender;
    const float norm = (modeToggle.selectedSegment == 0) ? 0.0f : 1.0f;
    [self pushParam:kModeId normalized:norm];
}

- (void)onBypass:(id)sender
{
    (void)sender;
    const BOOL bypassed = (bypassButton.state == NSControlStateValueOn);
    [self pushParam:kBypassId normalized:(bypassed ? 1.0f : 0.0f)];
    [self applyBypassAppearance:bypassed];
}

//------------------------------------------------------------------------
// Value fields
//------------------------------------------------------------------------
- (void)restoreField:(ZDValueField*)field
{
    const ParamID param = (ParamID)[field tag];
    [field setStringValue:ZDFormatValue(param, [self valueForParam:param])];
}

- (void)finishFieldEditing:(ZDValueField*)field
{
    [field setEditable:NO];
    [field setSelectable:NO];
    [field setDrawsBackground:NO];
    [field setFocusRingType:NSFocusRingTypeNone];
}

// Return / Tab / click elsewhere: commit the typed value (or revert when the
// text was not a number) and restore the label look.
- (void)controlTextDidEndEditing:(NSNotification*)notification
{
    ZDValueField* field = (ZDValueField*)notification.object;
    const ParamID param = (ParamID)[field tag];
    ZDArrowSlider* slider = sliders[@(param)];

    double value = 0.0;
    if (slider && ZDParseValue(param, [field stringValue], &value))
    {
        value = std::clamp(value, ZDMinForParam(param), ZDMaxForParam(param));
        [slider setDoubleValue:value];
        [self onSlider:slider];
        // The field editor may still be attached here, so set the formatted
        // text explicitly rather than relying on onSlider:'s update.
        [field setStringValue:ZDFormatValue(param, value)];
    }
    else
    {
        [self restoreField:field];
    }

    [self finishFieldEditing:field];
}

- (BOOL)control:(NSControl*)control textView:(NSTextView*)textView doCommandBySelector:(SEL)command
{
    (void)textView;
    if (command == @selector(cancelOperation:))
    {
        // Escape: drop the typed text, keep the committed value.
        ZDValueField* field = (ZDValueField*)control;
        [control abortEditing];
        [self restoreField:field];
        [self finishFieldEditing:field];
        [[control window] makeFirstResponder:nil];
        return YES;
    }
    return NO;
}

@end

//------------------------------------------------------------------------
// VST3 IPlugView wrapper
//------------------------------------------------------------------------
namespace Steinberg {
namespace Vst {
namespace DeEsser {

DeEsserView::DeEsserView(EditController* pController)
    : fController(pController)
    , fNativeView(nullptr)
    , fFrame(nullptr)
    , fRefCount(1)
{
}

DeEsserView::~DeEsserView()
{
    removed();
}

tresult PLUGIN_API DeEsserView::isPlatformTypeSupported(FIDString type)
{
    return (type && strcmp(type, kPlatformTypeNSView) == 0) ? kResultTrue : kResultFalse;
}

tresult PLUGIN_API DeEsserView::attached(void* parent, FIDString type)
{
    if (!parent || !type || strcmp(type, kPlatformTypeNSView) != 0)
        return kResultFalse;

    if (fNativeView)
        removed();

    NSView* parentView = (__bridge NSView*)parent;
    NSRect frame = [parentView bounds];
    if (frame.size.width < 1.0 || frame.size.height < 1.0)
        frame = NSMakeRect(0, 0, Theme::EditorWidth, Theme::EditorHeight);

    DeEsserMainView* view = [[DeEsserMainView alloc] initWithFrame:frame controller:fController];
    [view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    [parentView addSubview:view];

    // Transfer ownership to the C++ object (released in removed()).
    fNativeView = (__bridge_retained void*)view;
    return kResultTrue;
}

tresult PLUGIN_API DeEsserView::removed()
{
    if (fNativeView)
    {
        NSView* view = (__bridge_transfer NSView*)fNativeView;
        fNativeView = nullptr;
        [view removeFromSuperview];
    }
    return kResultTrue;
}

tresult PLUGIN_API DeEsserView::getSize(ViewRect* size)
{
    if (!size)
        return kResultFalse;
    size->left = 0;
    size->top = 0;
    size->right = Theme::EditorWidth;
    size->bottom = Theme::EditorHeight;
    return kResultTrue;
}

tresult PLUGIN_API DeEsserView::onSize(ViewRect* newSize)
{
    if (fNativeView && newSize)
    {
        NSView* view = (__bridge NSView*)fNativeView;
        [view setFrame:NSMakeRect(0, 0, newSize->right - newSize->left, newSize->bottom - newSize->top)];
        return kResultTrue;
    }
    return kResultFalse;
}

tresult PLUGIN_API DeEsserView::queryInterface(const TUID _iid, void** obj)
{
    if (!obj)
        return kResultFalse;

    if (memcmp(_iid, FUnknown::iid, sizeof(TUID)) == 0 ||
        memcmp(_iid, IPlugView::iid, sizeof(TUID)) == 0)
    {
        addRef();
        *obj = static_cast<IPlugView*>(this);
        return kResultTrue;
    }

    *obj = nullptr;
    return kResultFalse;
}

uint32 PLUGIN_API DeEsserView::addRef()
{
    return ++fRefCount;
}

uint32 PLUGIN_API DeEsserView::release()
{
    const uint32 count = --fRefCount;
    if (count == 0)
        delete this;
    return count;
}

} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
