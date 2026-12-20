#include "DeEsserViewWin.h"
#include "DeEsserIDs.h"
#include "DeEsserTheme.h"

#include "public.sdk/source/vst/vsteditcontroller.h"

#include <windowsx.h>
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>

// VST3 SDK module entry (public.sdk/source/main/dllmain.cpp): HINSTANCE of this DLL.
extern HINSTANCE ghInst;

namespace Steinberg {
namespace Vst {
namespace DeEsser {

namespace {

using Theme::Color;

const wchar_t kEditorClassName[] = L"ZDesVstEditorWindow";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerIntervalMs = 30;

// Font sizes in pixels at 96 dpi. Chosen to match the point sizes in
// DeEsserTheme.h so the Windows editor has the same optical type scale as
// the macOS AppKit panel.
constexpr int kTitleFontPx    = 16;
constexpr int kCreditFontPx   = 12;
constexpr int kSubtitleFontPx = 11;
constexpr int kLabelFontPx    = 12;
constexpr int kValueFontPx    = 12;
constexpr int kButtonFontPx   = 12;
constexpr int kToggleFontPx   = 12;
constexpr int kAnalyzerTitleFontPx = 12;
constexpr int kLegendFontPx   = 11;
constexpr int kSummaryFontPx  = 12;
constexpr int kTickFontPx     = 10;

// Smallest sizes the header pair may shrink to when it has to fit next to
// the Bypass button.
constexpr int kTitleMinPx  = 13;
constexpr int kCreditMinPx = 9;

constexpr wchar_t kTitleText[]  = L"ZERO-LATENCY DE-ESSER";
constexpr wchar_t kCreditText[] = L"by CDXXXVI";
constexpr int kHeaderRightGap = 10;
constexpr int kHeaderRight = Theme::BypassX - kHeaderRightGap;
constexpr int kHeaderWidth = kHeaderRight - Theme::TitleX;

// Slider knob geometry (matches the macOS knob: a 20 x 16 white capsule on a
// 6 px rail).
constexpr float kSliderTrackH = 6.0f;
constexpr float kSliderKnobW  = 20.0f;
constexpr float kSliderKnobH  = 16.0f;

// Colors not in the shared theme yet (the macOS slider uses the stock look).
constexpr Color kKnobFill   {1.000f, 1.000f, 1.000f, 1.000f};
constexpr Color kKnobBorder {0.000f, 0.000f, 0.000f, 0.260f};

struct RectI
{
    int x, y, w, h;
};

bool contains(const RectI& r, int x, int y, int padX = 0, int padY = 0)
{
    return x >= r.x - padX && x <= r.x + r.w + padX &&
           y >= r.y - padY && y <= r.y + r.h + padY;
}

//------------------------------------------------------------------------
// Layout (all coordinates in logical pixels, same numbers as the macOS view)
//------------------------------------------------------------------------
const RectI kTitleRect        {Theme::TitleX, Theme::TitleY, 260, Theme::TitleHeight};
const RectI kSubtitleRect     {Theme::SubtitleX, Theme::SubtitleY, Theme::SubtitleWidth, Theme::SubtitleHeight};
const RectI kBypassRect       {Theme::BypassX, Theme::BypassY, Theme::BypassWidth, Theme::BypassHeight};
const RectI kCardRect         {Theme::CardX, Theme::CardY, Theme::CardWidth, Theme::CardHeight};
const RectI kModeLabelRect    {Theme::ColRightX, Theme::Row4LabelY,
                               Theme::ColWidth - Theme::ValueWidth - 8, Theme::LabelHeight};
const RectI kModeRect         {Theme::ColRightX, Theme::Row4SliderY, Theme::ColWidth, Theme::ToggleHeight};
const RectI kGrLabelRect      {Theme::MeterX, Theme::MeterLabelY, 220, Theme::ValueHeight};
const RectI kGrValueRect      {Theme::MeterX + Theme::MeterWidth - 110, Theme::MeterLabelY - 1, 110, 16};
const RectI kMeterRect        {Theme::MeterX, Theme::MeterY, Theme::MeterWidth, Theme::MeterHeight};

struct SliderSpec
{
    ParamID id;
    const wchar_t* title;
    int x;
    int labelY;
    int sliderY;
};

constexpr SliderSpec kSliders[] = {
    {kFreqId,    L"FREQUENCY",     Theme::ColLeftX,  Theme::Row1LabelY, Theme::Row1SliderY},
    {kBandId,    L"BANDWIDTH (Q)", Theme::ColRightX, Theme::Row1LabelY, Theme::Row1SliderY},
    {kThreshId,  L"THRESHOLD",     Theme::ColLeftX,  Theme::Row2LabelY, Theme::Row2SliderY},
    {kRatioId,   L"RATIO",         Theme::ColRightX, Theme::Row2LabelY, Theme::Row2SliderY},
    {kAttackId,  L"ATTACK",        Theme::ColLeftX,  Theme::Row3LabelY, Theme::Row3SliderY},
    {kReleaseId, L"RELEASE",       Theme::ColRightX, Theme::Row3LabelY, Theme::Row3SliderY},
    {kMakeupId,  L"MAKE-UP GAIN",  Theme::ColLeftX,  Theme::Row4LabelY, Theme::Row4SliderY},
};

const SliderSpec* sliderSpec(ParamID id)
{
    for (const SliderSpec& s : kSliders)
    {
        if (s.id == id)
            return &s;
    }
    return nullptr;
}

bool isContinuousParam(ParamID id)
{
    return sliderSpec(id) != nullptr;
}

RectI labelRect(const SliderSpec& s)
{
    return {s.x, s.labelY, Theme::ColWidth - Theme::ValueWidth - 8, Theme::LabelHeight};
}

RectI valueRect(const SliderSpec& s)
{
    return {s.x + Theme::ColWidth - Theme::ValueWidth, s.labelY, Theme::ValueWidth, Theme::ValueHeight};
}

RectI sliderRect(const SliderSpec& s)
{
    return {s.x, s.sliderY, Theme::ColWidth, Theme::SliderHeight};
}

//------------------------------------------------------------------------
// Parameter ranges / formatting / parsing (mirrors the macOS view)
//------------------------------------------------------------------------
double minForParam(ParamID id)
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

double maxForParam(ParamID id)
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

std::wstring formatParamValue(ParamID id, double value)
{
    wchar_t buffer[64] = {};
    switch (id)
    {
        case kFreqId:
            swprintf(buffer, 64, L"%.2f kHz", value / 1000.0);
            break;
        case kBandId:
            swprintf(buffer, 64, L"%.2f Q", value);
            break;
        case kThreshId:
            swprintf(buffer, 64, L"%.1f dB", value);
            break;
        case kRatioId:
            swprintf(buffer, 64, L"%.1f : 1", value);
            break;
        case kAttackId:
            if (value < 9.995)
                swprintf(buffer, 64, L"%.2f ms", value);
            else
                swprintf(buffer, 64, L"%.1f ms", value);
            break;
        case kReleaseId:
            swprintf(buffer, 64, L"%.1f ms", value);
            break;
        case kMakeupId:
            swprintf(buffer, 64, L"%.1f dB", value);
            break;
        default:
            buffer[0] = 0;
            break;
    }
    return buffer;
}

// Locale-independent decimal parser for user-typed values: [+-]? digits
// (with an optional '.' and fraction) and an optional exponent. The C
// library's wcstod honours the process locale (a comma decimal separator on
// many Windows machines) and would misread "5.00 kHz".
bool parseDecimal(const std::wstring& s, double* outValue, size_t* outConsumed)
{
    size_t i = 0;
    const size_t n = s.size();
    if (i < n && (s[i] == L'+' || s[i] == L'-'))
        ++i;

    double value = 0.0;
    bool anyDigits = false;
    while (i < n && s[i] >= L'0' && s[i] <= L'9')
    {
        value = value * 10.0 + (double)(s[i] - L'0');
        anyDigits = true;
        ++i;
    }
    if (i < n && s[i] == L'.')
    {
        ++i;
        double scale = 0.1;
        while (i < n && s[i] >= L'0' && s[i] <= L'9')
        {
            value += (double)(s[i] - L'0') * scale;
            scale *= 0.1;
            anyDigits = true;
            ++i;
        }
    }
    if (!anyDigits)
        return false;

    if (i < n && (s[i] == L'e' || s[i] == L'E'))
    {
        size_t e = i + 1;
        bool negativeExp = false;
        if (e < n && (s[e] == L'+' || s[e] == L'-'))
        {
            negativeExp = (s[e] == L'-');
            ++e;
        }
        if (e >= n || s[e] < L'0' || s[e] > L'9')
            return false; // trailing "e" belongs to a unit, not the number
        int exponent = 0;
        while (e < n && s[e] >= L'0' && s[e] <= L'9')
        {
            if (exponent < 1000)
                exponent = exponent * 10 + (int)(s[e] - L'0');
            ++e;
        }
        value *= std::pow(10.0, negativeExp ? -(double)exponent : (double)exponent);
        i = e;
    }

    if (s[0] == L'-')
        value = -value;
    if (!std::isfinite(value))
        return false;

    if (outValue)
        *outValue = value;
    if (outConsumed)
        *outConsumed = i;
    return true;
}

// Accepts a plain number or a number with the parameter unit ("5 kHz",
// "5000 Hz", "4:1", "80 ms", ...), and a comma as decimal separator.
bool parseParamValue(ParamID id, const std::wstring& text, double* outValue)
{
    std::wstring cleaned;
    cleaned.reserve(text.size());
    for (const wchar_t ch : text)
    {
        if (ch == 0x2212) // minus sign
            cleaned.push_back(L'-');
        else if (ch == L',')
            cleaned.push_back(L'.');
        else if (!std::iswspace(ch))
            cleaned.push_back((wchar_t)std::towlower(ch));
    }
    if (cleaned.empty())
        return false;

    double value = 0.0;
    size_t consumed = 0;
    if (!parseDecimal(cleaned, &value, &consumed))
        return false;
    const std::wstring rest = cleaned.substr(consumed);

    bool ok = true;
    double result = value;
    switch (id)
    {
        case kFreqId:
            if (rest.empty() || rest == L"hz")
            {
                // Hz as typed
            }
            else if (rest == L"k" || rest == L"khz")
            {
                result *= 1000.0;
            }
            else
            {
                ok = false;
            }
            break;

        case kBandId:
            ok = rest.empty() || rest == L"q";
            break;

        case kRatioId:
            ok = rest.empty() || rest == L":1" || rest == L"x";
            break;

        case kThreshId:
        case kMakeupId:
            ok = rest.empty() || rest == L"db";
            break;

        case kAttackId:
        case kReleaseId:
            ok = rest.empty() || rest == L"ms";
            break;

        default:
            ok = false;
            break;
    }

    if (!ok || !std::isfinite(result))
        return false;

    if (outValue)
        *outValue = result;
    return true;
}

//------------------------------------------------------------------------
// Colour / geometry helpers
//------------------------------------------------------------------------
Gdiplus::Color gp(const Color& c)
{
    return Gdiplus::Color((BYTE)std::lround(c.a * 255.0f),
                          (BYTE)std::lround(c.r * 255.0f),
                          (BYTE)std::lround(c.g * 255.0f),
                          (BYTE)std::lround(c.b * 255.0f));
}

Gdiplus::Color gpA(const Color& c, float alpha)
{
    return Gdiplus::Color((BYTE)std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f),
                          (BYTE)std::lround(c.r * 255.0f),
                          (BYTE)std::lround(c.g * 255.0f),
                          (BYTE)std::lround(c.b * 255.0f));
}

COLORREF cr(const Color& c)
{
    return RGB((BYTE)std::lround(c.r * 255.0f),
               (BYTE)std::lround(c.g * 255.0f),
               (BYTE)std::lround(c.b * 255.0f));
}

Color mixColor(const Color& fg, const Color& bg, float amount)
{
    const float t = std::clamp(amount, 0.0f, 1.0f);
    return Color{fg.r * t + bg.r * (1.0f - t),
                 fg.g * t + bg.g * (1.0f - t),
                 fg.b * t + bg.b * (1.0f - t),
                 1.0f};
}

COLORREF blendRgb(COLORREF back, COLORREF front, float amount)
{
    const float a = std::clamp(amount, 0.0f, 1.0f);
    const auto mix = [a](int b, int f) {
        return (BYTE)std::lround((float)b + ((float)f - (float)b) * a);
    };
    return RGB(mix(GetRValue(back), GetRValue(front)),
               mix(GetGValue(back), GetGValue(front)),
               mix(GetBValue(back), GetBValue(front)));
}

Gdiplus::RectF gprect(const RectI& r)
{
    return Gdiplus::RectF((Gdiplus::REAL)r.x, (Gdiplus::REAL)r.y, (Gdiplus::REAL)r.w, (Gdiplus::REAL)r.h);
}

void addRoundRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& r, float radius)
{
    const float diameter = std::min(radius * 2.0f, std::min(r.Width, r.Height));
    if (diameter <= 0.0f)
    {
        path.AddRectangle(r);
        return;
    }

    Gdiplus::RectF arc(r.X, r.Y, diameter, diameter);
    path.AddArc(arc, 180.0f, 90.0f);
    arc.X = r.GetRight() - diameter;
    path.AddArc(arc, 270.0f, 90.0f);
    arc.Y = r.GetBottom() - diameter;
    path.AddArc(arc, 0.0f, 90.0f);
    arc.X = r.X;
    path.AddArc(arc, 90.0f, 90.0f);
    path.CloseFigure();
}

void fillRoundRect(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius,
                   const Gdiplus::Color& color)
{
    Gdiplus::GraphicsPath path;
    addRoundRect(path, r, radius);
    Gdiplus::SolidBrush brush(color);
    g.FillPath(&brush, &path);
}

void strokeRoundRect(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius,
                     const Gdiplus::Color& color, float width = 1.0f)
{
    Gdiplus::GraphicsPath path;
    addRoundRect(path, r, radius);
    Gdiplus::Pen pen(color, width);
    g.DrawPath(&pen, &path);
}

void fillRoundRectWithBorder(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius,
                             const Gdiplus::Color& fill, const Gdiplus::Color& border)
{
    fillRoundRect(g, r, radius, fill);
    strokeRoundRect(g, r, radius, border);
}

void fillCircle(Gdiplus::Graphics& g, float cx, float cy, float radius, const Gdiplus::Color& color)
{
    Gdiplus::SolidBrush brush(color);
    g.FillEllipse(&brush, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
}

//------------------------------------------------------------------------
// Text helpers (GDI for crisp ClearType text on top of the GDI+ shapes)
//------------------------------------------------------------------------
void drawText(HDC hdc, HFONT font, const Color& color, const wchar_t* text,
              const RectI& r, UINT align, int letterSpacing = 0)
{
    if (!font || !text)
        return;

    HGDIOBJ oldFont = SelectObject(hdc, font);
    const int oldMode = SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, cr(color));
    const int oldExtra = SetTextCharacterExtra(hdc, letterSpacing);

    // A little vertical slack so tall glyphs are never clipped; the visual
    // centre of the text stays exactly where the layout puts it.
    RECT rc{r.x, r.y - 1, r.x + r.w, r.y + r.h + 1};
    DrawTextW(hdc, text, -1, &rc, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | align);

    SetTextCharacterExtra(hdc, oldExtra);
    SetBkMode(hdc, oldMode);
    SelectObject(hdc, oldFont);
}

void measureText(HDC hdc, HFONT font, const std::wstring& text, int letterSpacing, SIZE* size)
{
    size->cx = 0;
    size->cy = 0;
    if (!font || text.empty())
        return;

    HGDIOBJ oldFont = SelectObject(hdc, font);
    const int oldExtra = SetTextCharacterExtra(hdc, letterSpacing);
    GetTextExtentPoint32W(hdc, text.c_str(), (int)text.size(), size);
    SetTextCharacterExtra(hdc, oldExtra);
    SelectObject(hdc, oldFont);
    size->cx += letterSpacing * (int)text.size();
}

int textWidth(HDC hdc, HFONT font, const wchar_t* text, int letterSpacing)
{
    if (!hdc || !font || !text)
        return 0;
    SIZE size{};
    measureText(hdc, font, std::wstring(text), letterSpacing, &size);
    return size.cx;
}

HFONT createFont(int pixelHeight, int weight)
{
    return CreateFontW(-pixelHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

//------------------------------------------------------------------------
// Slider: 6 px rounded rail, accent fill up to the knob, white capsule knob.
//------------------------------------------------------------------------
void drawSlider(Gdiplus::Graphics& g, const RectI& r, double fraction)
{
    const Gdiplus::RectF track((Gdiplus::REAL)r.x,
                               (Gdiplus::REAL)(r.y + (r.h - kSliderTrackH) / 2.0f),
                               (Gdiplus::REAL)r.w,
                               kSliderTrackH);
    const float knobRadius = kSliderKnobW / 2.0f;

    fillRoundRect(g, track, kSliderTrackH / 2.0f, gp(Theme::Track));

    const float centreX = track.X + knobRadius +
                          (float)std::clamp(fraction, 0.0, 1.0) * (track.Width - kSliderKnobW);
    const Gdiplus::RectF filled(track.X, track.Y, centreX - track.X, track.Height);
    if (filled.Width > 0.5f)
        fillRoundRect(g, filled, kSliderTrackH / 2.0f, gp(Theme::Accent));

    strokeRoundRect(g, track, kSliderTrackH / 2.0f, gp(Theme::TrackBorder));

    const float centreY = track.Y + track.Height / 2.0f;
    const Gdiplus::RectF knob(centreX - kSliderKnobW / 2.0f, centreY - kSliderKnobH / 2.0f,
                              kSliderKnobW, kSliderKnobH);
    fillRoundRect(g, knob, kSliderKnobH / 2.0f, gp(kKnobFill));
    strokeRoundRect(g, knob, kSliderKnobH / 2.0f, gp(kKnobBorder));
}

//------------------------------------------------------------------------
// Analyzer math (log-frequency axis, detector band response, FFT)
//------------------------------------------------------------------------
void zdesFft(float* re, float* im, int n)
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

double zdesFreqToX(double f, double fMin, double fMax, double x, double w)
{
    const double t = (std::log(f) - std::log(fMin)) / (std::log(fMax) - std::log(fMin));
    return x + t * w;
}

// -3 dB edges of the constant-peak band-pass.
void zdesBandEdges(double f0, double q, double* fLo, double* fHi)
{
    const double invQ = 1.0 / std::max(q, 0.01);
    const double xHi = 0.5 * (invQ + std::sqrt(invQ * invQ + 4.0));
    *fHi = f0 * xHi;
    *fLo = f0 / xHi;
}

double zdesBandMagnitude(double f, double f0, double q)
{
    const double xr = f / f0;
    const double r = xr / q;
    return r / std::sqrt((1.0 - xr * xr) * (1.0 - xr * xr) + r * r);
}

// Detector-band / graph geometry relative to the absolute editor coords.
struct GraphGeom
{
    int ax, ay, aw, ah;
    float gx, gy, gw, gh, baselineY, plotTop;
};

GraphGeom graphGeom()
{
    GraphGeom gm{};
    gm.ax = Theme::CardX;
    gm.ay = Theme::CardY;
    gm.aw = Theme::CardWidth;
    gm.ah = Theme::CardHeight;
    gm.gx = (float)(gm.ax + Theme::GraphInsetX);
    gm.gy = (float)(gm.ay + Theme::GraphInsetTop);
    gm.gw = (float)(gm.aw - 2 * Theme::GraphInsetX);
    gm.gh = (float)Theme::GraphHeight;
    gm.baselineY = gm.gy + gm.gh;
    gm.plotTop = gm.gy + kSpecTopPad;
    return gm;
}

float yForDb(float db, float plotTop, float baselineY)
{
    const float t = std::clamp((db - kSpecMinDb) / (0.0f - kSpecMinDb), 0.0f, 1.0f);
    return baselineY - t * (baselineY - plotTop);
}

// Legend texts/colors (IN · OUT · CUT) and frequency tick labels.
constexpr int kLegendCount = 3;
const wchar_t* const kLegendText[kLegendCount] = {L"IN", L"OUT", L"CUT"};
constexpr double kTickHz[] = {100.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0};
const wchar_t* const kTickLabels[] = {L"100", L"1k", L"2k", L"4k", L"8k", L"16k"};

} // namespace

//------------------------------------------------------------------------
DeEsserViewWin::DeEsserViewWin(EditController* pController)
    : fChild(nullptr)
    , fController(pController)
    , fFrame(nullptr)
    , fRefCount(1)
    , fTap(nullptr)
    , fHistoryCount(0)
    , fSpectrumReady(false)
    , fIdleTicks(0)
    , fFreqHz(kFreqDefaultHz)
    , fBandQ(kBandDefaultQ)
    , fBypassOn(false)
    , fDragParam(0)
    , fFocusParam(0)
    , fEditing(false)
    , fEditingParam(0)
    , fEditCaret(0)
    , fEditSelectAll(false)
    , fFontTitle(nullptr)
    , fFontCredit(nullptr)
    , fFontSubtitle(nullptr)
    , fFontLabel(nullptr)
    , fFontValue(nullptr)
    , fFontButton(nullptr)
    , fFontToggle(nullptr)
    , fFontAnalyzerTitle(nullptr)
    , fFontLegend(nullptr)
    , fFontSummary(nullptr)
    , fFontTick(nullptr)
    , fGdiplusToken(0)
    , fGdiplusReady(false)
{
    for (int i = 0; i < kSpecCols; ++i)
    {
        fInDb[i] = kSpecFloorDb;
        fOutDb[i] = kSpecFloorDb;
    }
    for (int i = 0; i < 3; ++i)
    {
        fLegendX[i] = 0;
        fLegendItemW[i] = 0;
    }

    // The analyzer tap lives in the controller and is reached through the
    // same private peer interface the processor uses.
    if (fController)
    {
        IAnalyzerPeer* peer = nullptr;
        if (fController->queryInterface(kAnalyzerPeerIID, (void**)&peer) == kResultTrue && peer)
        {
            fTap = peer->getAnalyzerTap();
            peer->releasePeer();
        }
    }
}

DeEsserViewWin::~DeEsserViewWin()
{
    removed();
}

//------------------------------------------------------------------------
LRESULT CALLBACK ZdesEditorWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    DeEsserViewWin* self = (DeEsserViewWin*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
    if (!self)
    {
        if (msg == WM_CREATE)
        {
            const CREATESTRUCTW* cs = (const CREATESTRUCTW*)lParam;
            self = (DeEsserViewWin*)cs->lpCreateParams;
            if (self)
            {
                SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)self);
                return self->ZdesOnCreate();
            }
        }
        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }

    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hWnd, &ps);
        self->ZdesOnPaint(dc);
        EndPaint(hWnd, &ps);
        return 0;
    }

    // PrintWindow() / WM_PRINT ask the window to paint into a caller-supplied
    // DC (used by the VST3 smoke test to capture the editor to a PNG, and by
    // some hosts for thumbnails); without this the custom-drawn content would
    // come out blank.
    case WM_PRINT:
    {
        HDC dc = (HDC)wParam;
        if (dc)
        {
            if (lParam & PRF_CLIENT)
                self->ZdesOnPaint(dc);
        }
        return 0;
    }

    case WM_PRINTCLIENT:
    {
        HDC dc = (HDC)wParam;
        if (dc)
            self->ZdesOnPaint(dc);
        return 0;
    }

    case WM_TIMER:
        if (wParam == kTimerId)
        {
            self->ZdesHandleTimer();
            return 0;
        }
        break;

    case WM_LBUTTONDOWN:
        SetFocus(hWnd);
        self->ZdesOnLButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;

    case WM_LBUTTONUP:
        self->ZdesOnLButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;

    case WM_MOUSEMOVE:
        if (wParam & MK_LBUTTON)
            self->ZdesOnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;

    case WM_KEYDOWN:
        self->ZdesOnKeyDown(wParam);
        return 0;

    case WM_CHAR:
        self->ZdesOnChar((wchar_t)wParam);
        return 0;

    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS | DLGC_WANTTAB;

    case WM_SETFOCUS:
        self->ZdesOnFocusChanged(true);
        return 0;

    case WM_KILLFOCUS:
        self->ZdesOnFocusChanged(false);
        return 0;

    case WM_SIZE:
        InvalidateRect(hWnd, nullptr, FALSE);
        return 0;

    case WM_DESTROY:
        KillTimer(hWnd, kTimerId);
        break;

    default:
        break;
    }

    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

bool registerEditorClass()
{
    static bool sRegistered = false;
    if (sRegistered)
        return true;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ZdesEditorWndProc;
    wc.hInstance = ghInst;
    wc.lpszClassName = kEditorClassName;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    if (!RegisterClassExW(&wc))
        return false;

    sRegistered = true;
    return true;
}

//------------------------------------------------------------------------
// IPlugView
//------------------------------------------------------------------------
tresult PLUGIN_API DeEsserViewWin::isPlatformTypeSupported(FIDString type)
{
    return (type && std::strcmp(type, "HWND") == 0) ? kResultTrue : kResultFalse;
}

tresult PLUGIN_API DeEsserViewWin::attached(void* parent, FIDString type)
{
    if (!parent || !type || std::strcmp(type, "HWND") != 0)
        return kResultFalse;

    if (fChild)
        removed();

    if (!registerEditorClass() || !ZdesStartGdiplus())
        return kResultFalse;

    ZdesEnsureFonts();

    fChild = CreateWindowExW(0, kEditorClassName, L"Zero-Latency De-Esser",
                             WS_CHILD | WS_VISIBLE, 0, 0,
                             Theme::EditorWidth, Theme::EditorHeight,
                             (HWND)parent, nullptr, ghInst, this);
    if (!fChild)
    {
        ZdesStopGdiplus();
        return kResultFalse;
    }

    fHistoryCount = 0;
    fSpectrumReady = false;
    fIdleTicks = 0;
    for (int i = 0; i < kSpecCols; ++i)
    {
        fInDb[i] = kSpecFloorDb;
        fOutDb[i] = kSpecFloorDb;
    }

    if (fController)
    {
        fBypassOn = fController->getParamNormalized(kBypassId) >= 0.5f;
        fFreqHz = (float)ZdesValueFor(kFreqId);
        fBandQ = (float)ZdesValueFor(kBandId);
    }

    SetTimer(fChild, kTimerId, kTimerIntervalMs, nullptr);
    InvalidateRect(fChild, nullptr, FALSE);
    return kResultTrue;
}

tresult PLUGIN_API DeEsserViewWin::removed()
{
    if (fDragParam != 0 && fChild && GetCapture() == fChild)
        ReleaseCapture();

    fDragParam = 0;
    fFocusParam = 0;
    fEditing = false;
    fEditingParam = 0;
    fEditBuffer.clear();
    fEditSelectAll = false;

    if (fChild)
    {
        KillTimer(fChild, kTimerId);
        DestroyWindow(fChild);
        fChild = nullptr;
    }

    ZdesReleaseFonts();
    ZdesStopGdiplus();
    return kResultTrue;
}

tresult PLUGIN_API DeEsserViewWin::getSize(ViewRect* size)
{
    if (!size)
        return kResultFalse;
    size->left = 0;
    size->top = 0;
    size->right = Theme::EditorWidth;
    size->bottom = Theme::EditorHeight;
    return kResultTrue;
}

tresult PLUGIN_API DeEsserViewWin::onSize(ViewRect* newSize)
{
    (void)newSize;
    if (fChild)
        InvalidateRect(fChild, nullptr, FALSE);
    return kResultTrue;
}

tresult PLUGIN_API DeEsserViewWin::queryInterface(const TUID _iid, void** obj)
{
    if (!obj)
        return kResultFalse;

    if (std::memcmp(_iid, FUnknown::iid, sizeof(TUID)) == 0 ||
        std::memcmp(_iid, IPlugView::iid, sizeof(TUID)) == 0)
    {
        addRef();
        *obj = static_cast<IPlugView*>(this);
        return kResultTrue;
    }

    *obj = nullptr;
    return kResultFalse;
}

uint32 PLUGIN_API DeEsserViewWin::addRef()
{
    return ++fRefCount;
}

uint32 PLUGIN_API DeEsserViewWin::release()
{
    const uint32 count = --fRefCount;
    if (count == 0)
        delete this;
    return count;
}

//------------------------------------------------------------------------
// Resources
//------------------------------------------------------------------------
LRESULT DeEsserViewWin::ZdesOnCreate()
{
    return 0;
}

void DeEsserViewWin::ZdesEnsureFonts()
{
    if (fFontTitle)
        return;

    // The title and the author credit share the header row that ends just
    // before the Bypass button; Segoe UI is wider than SF, so shrink the
    // pair (credit first, then the title) until the row fits.
    int titlePx = kTitleFontPx;
    int creditPx = kCreditFontPx;
    HFONT titleFont = createFont(titlePx, FW_SEMIBOLD);
    HFONT creditFont = createFont(creditPx, FW_MEDIUM);

    HDC dc = GetDC(nullptr);
    if (dc)
    {
        while (titleFont && creditFont &&
               textWidth(dc, titleFont, kTitleText, 1) + Theme::CreditGap +
                       textWidth(dc, creditFont, kCreditText, 0) >
                   kHeaderWidth)
        {
            if (creditPx > kCreditMinPx)
            {
                DeleteObject(creditFont);
                creditFont = createFont(--creditPx, FW_MEDIUM);
            }
            else if (titlePx > kTitleMinPx)
            {
                DeleteObject(titleFont);
                titleFont = createFont(--titlePx, FW_SEMIBOLD);
            }
            else
            {
                break;
            }
        }
    }

    fFontTitle = titleFont;
    fFontCredit = creditFont;
    fFontSubtitle = createFont(kSubtitleFontPx, FW_MEDIUM);
    fFontLabel = createFont(kLabelFontPx, FW_SEMIBOLD);
    fFontValue = createFont(kValueFontPx, FW_MEDIUM);
    fFontButton = createFont(kButtonFontPx, FW_SEMIBOLD);
    fFontToggle = createFont(kToggleFontPx, FW_SEMIBOLD);
    fFontAnalyzerTitle = createFont(kAnalyzerTitleFontPx, FW_SEMIBOLD);
    fFontLegend = createFont(kLegendFontPx, FW_SEMIBOLD);
    fFontSummary = createFont(kSummaryFontPx, FW_MEDIUM);
    fFontTick = createFont(kTickFontPx, FW_MEDIUM);

    // Legend layout (IN · OUT · CUT) is static once the fonts exist.
    if (dc)
    {
        const double dotSize = 5.0, dotTextGap = 3.5, itemGap = 11.0;
        double itemWidths[kLegendCount] = {};
        double total = 0.0;
        for (int i = 0; i < kLegendCount; ++i)
        {
            itemWidths[i] = dotSize + dotTextGap +
                            (double)textWidth(dc, fFontLegend, kLegendText[i], 1);
            total += itemWidths[i] + (i > 0 ? itemGap : 0.0);
        }
        const int legendRight = Theme::CardX + Theme::CardWidth - 14 - 132;
        double lx = (double)legendRight - total;
        for (int i = 0; i < kLegendCount; ++i)
        {
            fLegendX[i] = (int)std::lround(lx);
            fLegendItemW[i] = (int)std::lround(itemWidths[i]);
            lx += itemWidths[i] + itemGap;
        }
    }

    if (dc)
        ReleaseDC(nullptr, dc);
}

void DeEsserViewWin::ZdesReleaseFonts()
{
    for (HFONT* font : {&fFontTitle, &fFontCredit, &fFontSubtitle, &fFontLabel,
                        &fFontValue, &fFontButton, &fFontToggle, &fFontAnalyzerTitle,
                        &fFontLegend, &fFontSummary, &fFontTick})
    {
        if (*font)
        {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
}

bool DeEsserViewWin::ZdesStartGdiplus()
{
    if (fGdiplusReady)
        return true;

    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&fGdiplusToken, &input, nullptr) != Gdiplus::Ok)
        return false;

    fGdiplusReady = true;
    return true;
}

void DeEsserViewWin::ZdesStopGdiplus()
{
    if (!fGdiplusReady)
        return;

    Gdiplus::GdiplusShutdown(fGdiplusToken);
    fGdiplusToken = 0;
    fGdiplusReady = false;
}

//------------------------------------------------------------------------
// Painting
//------------------------------------------------------------------------
void DeEsserViewWin::ZdesRedraw()
{
    if (fChild)
        InvalidateRect(fChild, nullptr, FALSE);
}

void DeEsserViewWin::ZdesOnPaint(HDC dc)
{
    if (!fChild || !fGdiplusReady)
        return;

    RECT client{};
    GetClientRect(fChild, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0)
        return;

    HDC memDc = CreateCompatibleDC(dc);
    if (!memDc)
        return;

    // Explicit 32-bit top-down DIB section: CreateCompatibleBitmap(dc) would
    // follow the format of whatever bitmap happens to be selected in dc, which
    // can be monochrome when dc is a memory DC (e.g. a host/PrintWindow capture
    // passing its own backing store).
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* dibBits = nullptr;
    HBITMAP bitmap = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
    if (!bitmap)
    {
        DeleteDC(memDc);
        return;
    }

    HGDIOBJ oldBitmap = SelectObject(memDc, bitmap);

    {
        Gdiplus::Graphics graphics(memDc);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        graphics.SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);
        ZdesDrawShapes(graphics);
    }

    // GDI text on top of the GDI+ shapes: crisp and the metrics are exact.
    ZdesDrawTexts(memDc);

    // Bypass dims the analyzer card (applied after the text so the whole card
    // fades, exactly like the macOS view's alphaValue).
    if (fBypassOn)
        ZdesDrawOverlays(memDc);

    BitBlt(dc, 0, 0, width, height, memDc, 0, 0, SRCCOPY);

    SelectObject(memDc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memDc);
}

void DeEsserViewWin::ZdesDrawShapes(Gdiplus::Graphics& g)
{
    g.Clear(gp(Theme::Background));

    // ---- Bypass button --------------------------------------------------
    {
        const Gdiplus::Color fill = fBypassOn ? gp(Theme::Accent) : gp(Theme::Card);
        const Gdiplus::Color border = fBypassOn ? gpA(Theme::TextPrimary, 0.24f)
                                                : gpA(Theme::TextPrimary, 0.16f);
        fillRoundRectWithBorder(g, gprect(kBypassRect), (float)Theme::BypassRadius, fill, border);
        if (fFocusParam == kBypassId)
        {
            const Gdiplus::RectF ring((Gdiplus::REAL)(kBypassRect.x + 1), (Gdiplus::REAL)(kBypassRect.y + 1),
                                      (Gdiplus::REAL)(kBypassRect.w - 2), (Gdiplus::REAL)(kBypassRect.h - 2));
            strokeRoundRect(g, ring, (float)Theme::BypassRadius, gpA(Theme::Accent, 0.55f), 1.5f);
        }
    }

    // ---- Sibilance analyzer card ---------------------------------------
    fillRoundRectWithBorder(g, gprect(kCardRect), (float)Theme::CardRadius,
                            gp(Theme::Card), gp(Theme::CardBorder));
    ZdesDrawAnalyzerShapes(g);

    // ---- Sliders --------------------------------------------------------
    for (const SliderSpec& s : kSliders)
    {
        drawSlider(g, sliderRect(s), ZdesNorm(s.id));
    }

    // ---- Value field being edited ---------------------------------------
    if (fEditing && fEditingParam)
    {
        if (const SliderSpec* s = sliderSpec(fEditingParam))
        {
            const RectI base = valueRect(*s);
            const RectI box{base.x - 6, base.y - 3, base.w + 8, base.h + 6};
            fillRoundRect(g, gprect(box), 4.0f, gp(Theme::FieldEditFill));
        }
    }

    // ---- Mode toggle (FULL / PARALLEL) ----------------------------------
    {
        fillRoundRectWithBorder(g, gprect(kModeRect), 6.5f,
                                gp(Theme::ToggleBackground), gp(Theme::ToggleBorder));
        const float pad = 3.0f;
        const float segW = (float)(kModeRect.w - 2.0f * pad) / 2.0f;
        const int segment = (fController && fController->getParamNormalized(kModeId) >= 0.5f) ? 1 : 0;
        const Gdiplus::RectF selected((Gdiplus::REAL)(kModeRect.x + pad + segment * segW),
                                      (Gdiplus::REAL)(kModeRect.y + pad),
                                      (Gdiplus::REAL)segW,
                                      (Gdiplus::REAL)(kModeRect.h - 2.0f * pad));
        fillRoundRect(g, selected, 5.0f, gp(Theme::Accent));

        if (fFocusParam == kModeId)
        {
            const Gdiplus::RectF ring((Gdiplus::REAL)(kModeRect.x + 1), (Gdiplus::REAL)(kModeRect.y + 1),
                                      (Gdiplus::REAL)(kModeRect.w - 2), (Gdiplus::REAL)(kModeRect.h - 2));
            strokeRoundRect(g, ring, 6.0f, gpA(Theme::Accent, 0.55f), 1.5f);
        }
    }

    // ---- Gain-reduction meter -------------------------------------------
    {
        const Gdiplus::RectF meter = gprect(kMeterRect);
        fillRoundRect(g, meter, (float)Theme::MeterRadius, gp(Theme::MeterBackground));

        float grDb = grMeterDb().load(std::memory_order_relaxed);
        grDb = std::clamp(grDb, -60.0f, 0.0f);
        const float amount = std::clamp(-grDb / Theme::MeterScaleDb, 0.0f, 1.0f);

        if (amount > 0.001f)
        {
            const Gdiplus::RectF inner(meter.X + 2.0f, meter.Y + 2.0f,
                                       meter.Width - 4.0f, meter.Height - 4.0f);
            const Gdiplus::RectF bar(inner.X, inner.Y, inner.Width * amount, inner.Height);
            Gdiplus::GraphicsPath clip;
            addRoundRect(clip, bar, 2.5f);

            const Gdiplus::GraphicsState state = g.Save();
            g.SetClip(&clip);

            Gdiplus::LinearGradientBrush gradient(inner, gp(Theme::MeterGreen),
                                                  gp(Theme::MeterRed),
                                                  Gdiplus::LinearGradientModeHorizontal);
            const Gdiplus::Color stops[4] = {gp(Theme::MeterGreen), gp(Theme::MeterGreen),
                                             gp(Theme::MeterAmber), gp(Theme::MeterRed)};
            const Gdiplus::REAL positions[4] = {0.0f, 0.35f, 0.70f, 1.0f};
            gradient.SetInterpolationColors(stops, positions, 4);

            g.FillRectangle(&gradient, inner);
            g.Restore(state);
        }

        for (int db = 6; db < (int)Theme::MeterScaleDb; db += 6)
        {
            const Gdiplus::REAL x = meter.X + meter.Width * ((Gdiplus::REAL)db / Theme::MeterScaleDb);
            Gdiplus::SolidBrush tick(gp(Theme::MeterTick));
            g.FillRectangle(&tick, x, meter.Y + 3.0f, 1.0f, meter.Height - 6.0f);
        }

        strokeRoundRect(g, meter, (float)Theme::MeterRadius, gp(Theme::MeterBorder));

        // Dim the meter while bypassed, like the macOS view's alpha.
        if (fBypassOn)
        {
            const float alpha = 1.0f - Theme::MeterBypassedAlpha;
            fillRoundRect(g, meter, (float)Theme::MeterRadius, gpA(Theme::Background, alpha));
        }
    }
}

void DeEsserViewWin::ZdesDrawAnalyzerShapes(Gdiplus::Graphics& g)
{
    const GraphGeom gm = graphGeom();
    const double fMin = Theme::GraphMinHz;
    const double fMax = Theme::GraphMaxHz;
    const double f0 = std::max((double)fFreqHz, 1.0);
    const double q = std::max((double)fBandQ, 0.01);

    // Detector-band zone: -3 dB edges of the band-pass, tinted behind the
    // spectrum so the area the de-esser listens to is always visible.
    double fLo = 0.0, fHi = 0.0;
    zdesBandEdges(f0, q, &fLo, &fHi);
    const float xBandLo = (float)std::clamp(
        zdesFreqToX(fLo, fMin, fMax, gm.gx, gm.gw), (double)gm.gx, (double)(gm.gx + gm.gw));
    const float xBandHi = (float)std::clamp(
        zdesFreqToX(fHi, fMin, fMax, gm.gx, gm.gw), (double)gm.gx, (double)(gm.gx + gm.gw));
    if (xBandHi - xBandLo >= 1.0f)
    {
        Gdiplus::SolidBrush zone(gp(Theme::BandZoneFill));
        g.FillRectangle(&zone, xBandLo, gm.gy, xBandHi - xBandLo, gm.gh);
        Gdiplus::SolidBrush edge(gp(Theme::BandZoneEdge));
        g.FillRectangle(&edge, xBandLo, gm.gy, 1.0f, gm.gh);
        g.FillRectangle(&edge, xBandHi - 1.0f, gm.gy, 1.0f, gm.gh);
    }

    // Frequency grid (100 Hz - 20 kHz log axis)
    {
        Gdiplus::SolidBrush grid(gp(Theme::GraphGrid));
        for (const double hz : kTickHz)
        {
            const float x = (float)zdesFreqToX(std::clamp(hz, fMin, fMax), fMin, fMax, gm.gx, gm.gw);
            g.FillRectangle(&grid, x, gm.gy, 1.0f, gm.gh);
        }
    }

    // Level grid (-24 / -48 dBFS) and baseline
    {
        Gdiplus::SolidBrush grid(gp(Theme::GraphGrid));
        for (float db = -24.0f; db > kSpecMinDb; db -= 24.0f)
        {
            const float y = yForDb(db, gm.plotTop, gm.baselineY);
            g.FillRectangle(&grid, gm.gx, y, gm.gw, 1.0f);
        }
        Gdiplus::SolidBrush axis(gp(Theme::GraphAxis));
        g.FillRectangle(&axis, gm.gx, gm.baselineY, gm.gw, 1.0f);
    }

    // Live spectrum
    if (fSpectrumReady)
    {
        const float dx = gm.gw / (float)kSpecCols;
        float xs[kSpecCols];
        float yIn[kSpecCols];
        float yOut[kSpecCols];
        for (int c = 0; c < kSpecCols; ++c)
        {
            xs[c] = gm.gx + ((float)c + 0.5f) * dx;
            yIn[c] = yForDb(fInDb[c], gm.plotTop, gm.baselineY);
            yOut[c] = yForDb(fOutDb[c], gm.plotTop, gm.baselineY);
        }

        // Input spectrum: soft blue fill under the curve.
        {
            std::array<Gdiplus::PointF, kSpecCols + 2> pts{};
            int n = 0;
            pts[(size_t)n++] = Gdiplus::PointF(gm.gx, gm.baselineY);
            for (int c = 0; c < kSpecCols; ++c)
                pts[(size_t)n++] = Gdiplus::PointF(xs[c], yIn[c]);
            pts[(size_t)n++] = Gdiplus::PointF(gm.gx + gm.gw, gm.baselineY);

            Gdiplus::LinearGradientBrush fillGradient(
                Gdiplus::PointF(gm.gx, gm.plotTop), Gdiplus::PointF(gm.gx, gm.baselineY),
                gp(Theme::SpectrumFillTop), gp(Theme::SpectrumFillBottom));
            g.FillPolygon(&fillGradient, pts.data(), n);
        }

        // Removed energy: where the output is below the input, fill the gap
        // between the two curves with warm amber. Each contiguous run is a
        // polygon that tapers to the input line half a column outside its
        // ends, so even a single narrow peak gets a visible wedge.
        {
            bool isCut[kSpecCols];
            for (int k = 0; k < kSpecCols; ++k)
            {
                const float cut = fInDb[k] - fOutDb[k];
                isCut[k] = (cut > 0.3f && fInDb[k] > kSpecFloorDb + 2.0f &&
                            yOut[k] - yIn[k] >= 0.75f);
            }
            Gdiplus::SolidBrush cutBrush(gp(Theme::CutFill));
            std::array<Gdiplus::PointF, 2 * kSpecCols + 4> pts{};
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

                const float xL = xs[start] - dx * 0.5f;
                const float xR = xs[end] + dx * 0.5f;
                const float yL = (start > 0) ? 0.5f * (yIn[start] + yIn[start - 1]) : yIn[start];
                const float yR = (end + 1 < kSpecCols) ? 0.5f * (yIn[end] + yIn[end + 1]) : yIn[end];

                int n = 0;
                pts[(size_t)n++] = Gdiplus::PointF(xL, yL);
                for (int k = start; k <= end; ++k)
                    pts[(size_t)n++] = Gdiplus::PointF(xs[k], yIn[k]);
                pts[(size_t)n++] = Gdiplus::PointF(xR, yR);
                for (int k = end; k >= start; --k)
                    pts[(size_t)n++] = Gdiplus::PointF(xs[k], yOut[k]);
                g.FillPolygon(&cutBrush, pts.data(), n);
            }
        }

        // Input line (blue) and output line (white) on top.
        std::array<Gdiplus::PointF, kSpecCols> inPts{};
        std::array<Gdiplus::PointF, kSpecCols> outPts{};
        for (int k = 0; k < kSpecCols; ++k)
        {
            inPts[(size_t)k] = Gdiplus::PointF(xs[k], yIn[k]);
            outPts[(size_t)k] = Gdiplus::PointF(xs[k], yOut[k]);
        }

        {
            Gdiplus::Pen inPen(gp(Theme::SpectrumLine), 1.7f);
            inPen.SetLineJoin(Gdiplus::LineJoinRound);
            inPen.SetStartCap(Gdiplus::LineCapRound);
            inPen.SetEndCap(Gdiplus::LineCapRound);
            g.DrawLines(&inPen, inPts.data(), kSpecCols);

            Gdiplus::Pen outPen(gp(Theme::SpectrumOutLine), 1.35f);
            outPen.SetLineJoin(Gdiplus::LineJoinRound);
            outPen.SetStartCap(Gdiplus::LineCapRound);
            outPen.SetEndCap(Gdiplus::LineCapRound);
            g.DrawLines(&outPen, outPts.data(), kSpecCols);
        }
    }

    // Detector-band response curve (bell) over the live spectrum.
    {
        constexpr int kSteps = 220;
        std::array<Gdiplus::PointF, kSteps + 1> curve{};
        for (int i = 0; i <= kSteps; ++i)
        {
            const double t = (double)i / (double)kSteps;
            const double f = fMin * std::pow(fMax / fMin, t);
            const double mag = zdesBandMagnitude(f, f0, q);
            const float px = gm.gx + (float)t * gm.gw;
            const float py = gm.baselineY - (float)mag * (gm.baselineY - gm.plotTop);
            curve[(size_t)i] = Gdiplus::PointF(px, py);
        }
        Gdiplus::Pen curvePen(gpA(Theme::Accent, 0.95f), 1.6f);
        curvePen.SetLineJoin(Gdiplus::LineJoinRound);
        curvePen.SetStartCap(Gdiplus::LineCapRound);
        curvePen.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLines(&curvePen, curve.data(), kSteps + 1);
    }

    // Center marker at the band peak
    {
        const float x0 = (float)zdesFreqToX(f0, fMin, fMax, gm.gx, gm.gw);
        fillCircle(g, x0, gm.plotTop, 7.0f, gpA(Theme::Accent, 0.16f));
        fillCircle(g, x0, gm.plotTop, 2.5f, gp(Theme::GraphMarker));
    }

    // Legend dots (text is drawn in the GDI pass)
    {
        const Gdiplus::Color dotColors[kLegendCount] = {
            gp(Theme::SpectrumLine), gp(Theme::SpectrumOutLine), gp(Theme::CutDot)};
        for (int i = 0; i < kLegendCount; ++i)
            fillCircle(g, (float)fLegendX[i] + 2.5f, (float)gm.ay + 16.5f, 2.5f, dotColors[i]);
    }
}

void DeEsserViewWin::ZdesDrawTexts(HDC hdc)
{
    // ---- Header ---------------------------------------------------------
    SIZE titleSize{};
    measureText(hdc, fFontTitle, kTitleText, 1, &titleSize);
    drawText(hdc, fFontTitle, Theme::TextPrimary, kTitleText, kTitleRect, DT_LEFT, 1);

    const int creditX = kTitleRect.x + titleSize.cx + Theme::CreditGap;
    const RectI creditRect{creditX, Theme::TitleY,
                           std::max(0, kHeaderRight - creditX), Theme::CreditHeight};
    drawText(hdc, fFontCredit, Theme::TextMuted, kCreditText, creditRect,
             DT_LEFT | DT_END_ELLIPSIS, 0);

    drawText(hdc, fFontSubtitle, Theme::TextSubtle,
             L"SIBILANCE CONTROL  \u00B7  0 SAMPLES LATENCY", kSubtitleRect, DT_LEFT, 1);

    drawText(hdc, fFontButton, Theme::TextPrimary,
             fBypassOn ? L"BYPASSED" : L"BYPASS", kBypassRect, DT_CENTER, 1);

    // ---- Analyzer card text ---------------------------------------------
    const GraphGeom gm = graphGeom();
    {
        const RectI aTitle{Theme::CardX + 14, Theme::CardY + 10, 220, 14};
        drawText(hdc, fFontAnalyzerTitle, Theme::TextMuted,
                 L"SIBILANCE ANALYZER", aTitle, DT_LEFT, 1);

        wchar_t summaryText[64] = {};
        swprintf(summaryText, 64, L"%.2f kHz  \u00B7  Q %.2f",
                 (double)fFreqHz / 1000.0, (double)fBandQ);
        const RectI summaryRect{Theme::CardX + Theme::CardWidth - 14 - 126,
                                Theme::CardY + 9, 126, 15};
        drawText(hdc, fFontSummary, Theme::TextPrimary, summaryText,
                 summaryRect, DT_RIGHT, 0);

        for (int i = 0; i < kLegendCount; ++i)
        {
            const RectI itemRect{fLegendX[i] + 8, Theme::CardY + 9, fLegendItemW[i], 15};
            drawText(hdc, fFontLegend, Theme::TextMuted, kLegendText[i], itemRect, DT_LEFT, 1);
        }

        for (int i = 0; i < 6; ++i)
        {
            const double x = zdesFreqToX(kTickHz[i], Theme::GraphMinHz, Theme::GraphMaxHz,
                                         gm.gx, gm.gw);
            const RectI tickRect{(int)std::lround(x) - 20, (int)gm.baselineY + 4, 40, 12};
            drawText(hdc, fFontTick, Theme::TextSubtle, kTickLabels[i], tickRect, DT_CENTER, 0);
        }
    }

    // ---- Sliders: labels and numeric value fields -----------------------
    const auto drawValue = [&](const RectI& rect, const std::wstring& text, bool editing)
    {
        SIZE full{};
        measureText(hdc, fFontValue, text, 0, &full);
        const int right = rect.x + rect.w;

        if (editing && fEditSelectAll && full.cx > 0)
        {
            const COLORREF selection = blendRgb(cr(Theme::Background), cr(Theme::Accent), 0.35f);
            HBRUSH brush = CreateSolidBrush(selection);
            RECT sel{right - full.cx - 1, rect.y + 2, right + 1, rect.y + rect.h - 2};
            FillRect(hdc, &sel, brush);
            DeleteObject(brush);
        }

        drawText(hdc, fFontValue, Theme::TextPrimary, text.c_str(), rect, DT_RIGHT, 0);

        if (editing && GetFocus() == fChild && ((GetTickCount() / 500) & 1) == 0)
        {
            SIZE prefix{};
            measureText(hdc, fFontValue, text.substr(0, fEditCaret), 0, &prefix);
            const int caretX = right - full.cx + prefix.cx;
            if (caretX >= rect.x && caretX <= rect.x + rect.w + 2)
            {
                HPEN pen = CreatePen(PS_SOLID, 1, cr(Theme::TextPrimary));
                HGDIOBJ oldPen = SelectObject(hdc, pen);
                MoveToEx(hdc, caretX, rect.y + 2, nullptr);
                LineTo(hdc, caretX, rect.y + rect.h - 2);
                SelectObject(hdc, oldPen);
                DeleteObject(pen);
            }
        }
    };

    for (const SliderSpec& s : kSliders)
    {
        drawText(hdc, fFontLabel, Theme::TextMuted, s.title, labelRect(s), DT_LEFT, 1);

        const RectI vr = valueRect(s);
        if (fEditing && fEditingParam == s.id)
            drawValue(vr, fEditBuffer, true);
        else
            drawValue(vr, formatParamValue(s.id, ZdesValueFor(s.id)), false);
    }

    // ---- Mode toggle text -----------------------------------------------
    drawText(hdc, fFontLabel, Theme::TextMuted, L"MODE", kModeLabelRect, DT_LEFT, 1);
    {
        const float pad = 3.0f;
        const float segW = (float)(kModeRect.w - 2.0f * pad) / 2.0f;
        const int segment = (fController && fController->getParamNormalized(kModeId) >= 0.5f) ? 1 : 0;
        const wchar_t* titles[2] = {L"FULL", L"PARALLEL"};
        for (int i = 0; i < 2; ++i)
        {
            const RectI segRect{(int)(kModeRect.x + pad + i * segW), kModeRect.y,
                                (int)segW, kModeRect.h};
            drawText(hdc, fFontToggle,
                     i == segment ? Theme::TextPrimary : Theme::TextMuted,
                     titles[i], segRect, DT_CENTER, 1);
        }
    }

    // ---- Gain-reduction labels / readout --------------------------------
    drawText(hdc, fFontLabel, Theme::TextMuted, L"GAIN REDUCTION", kGrLabelRect, DT_LEFT, 1);
    {
        float grDb = grMeterDb().load(std::memory_order_relaxed);
        grDb = std::clamp(grDb, -60.0f, 0.0f);
        wchar_t text[32] = {};
        if (grDb < -0.05f)
            swprintf(text, 32, L"%.1f dB", (double)grDb);
        else
            swprintf(text, 32, L"0.0 dB");

        const Color grColor = fBypassOn ? mixColor(Theme::TextPrimary, Theme::Background, 0.60f)
                                        : Theme::TextPrimary;
        drawText(hdc, fFontValue, grColor, text, kGrValueRect, DT_RIGHT, 0);
    }
}

void DeEsserViewWin::ZdesDrawOverlays(HDC dc)
{
    // The macOS view sets the analyzer card's alpha to AnalyzerBypassedAlpha
    // while bypassed; compositing the background at the complementary alpha
    // over the finished card reproduces the same fade.
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    const float alpha = 1.0f - Theme::AnalyzerBypassedAlpha;
    fillRoundRect(g, gprect(kCardRect), (float)Theme::CardRadius,
                  gpA(Theme::Background, alpha));
}

//------------------------------------------------------------------------
// Timer / analyzer
//------------------------------------------------------------------------
void DeEsserViewWin::ZdesHandleTimer()
{
    if (!fChild)
        return;

    ZdesSyncFromController();
    ZdesRefreshAnalyzer();
    InvalidateRect(fChild, nullptr, FALSE);
}

void DeEsserViewWin::ZdesSyncFromController()
{
    if (!fChild || !fController)
        return;

    fBypassOn = fController->getParamNormalized(kBypassId) >= 0.5f;
    fFreqHz = (float)ZdesValueFor(kFreqId);
    fBandQ = (float)ZdesValueFor(kBandId);
}

void DeEsserViewWin::ZdesAppendFrames(const AnalyzerTap::Frame* frames, uint32_t count)
{
    if (count >= (uint32_t)kFftSize)
    {
        std::memcpy(fHistory, frames + (count - kFftSize), sizeof(AnalyzerTap::Frame) * kFftSize);
        fHistoryCount = kFftSize;
        return;
    }

    const uint32_t keep = std::min(fHistoryCount, (uint32_t)kFftSize - count);
    if (keep > 0 && keep != fHistoryCount)
        std::memmove(fHistory, fHistory + (fHistoryCount - keep), sizeof(AnalyzerTap::Frame) * keep);
    std::memcpy(fHistory + keep, frames, sizeof(AnalyzerTap::Frame) * count);
    fHistoryCount = keep + count;
}

void DeEsserViewWin::ZdesComputeSpectrum()
{
    const float sr = (fTap && fTap->sampleRate() > 1000.0f) ? fTap->sampleRate() : 48000.0f;
    static const std::array<float, kFftSize> window = []() {
        std::array<float, kFftSize> w{};
        const double kPi = 3.14159265358979323846;
        for (int i = 0; i < kFftSize; ++i)
            w[(size_t)i] = (float)(0.5 - 0.5 * std::cos(2.0 * kPi * i / kFftSize));
        return w;
    }();

    std::array<float, kFftSize> inRe{}, inIm{}, outRe{}, outIm{};
    for (int i = 0; i < kFftSize; ++i)
    {
        inRe[(size_t)i] = fHistory[i].in * window[(size_t)i];
        outRe[(size_t)i] = fHistory[i].out * window[(size_t)i];
    }
    zdesFft(inRe.data(), inIm.data(), kFftSize);
    zdesFft(outRe.data(), outIm.data(), kFftSize);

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
            const float magIn = 4.0f * std::sqrt(inRe[(size_t)k] * inRe[(size_t)k] +
                                                 inIm[(size_t)k] * inIm[(size_t)k]) /
                                (float)kFftSize;
            const float magOut = 4.0f * std::sqrt(outRe[(size_t)k] * outRe[(size_t)k] +
                                                  outIm[(size_t)k] * outIm[(size_t)k]) /
                                 (float)kFftSize;
            const float dbIn = std::max(kSpecFloorDb, 20.0f * std::log10(std::max(magIn, 1.0e-5f)));
            const float dbOut = std::max(kSpecFloorDb, 20.0f * std::log10(std::max(magOut, 1.0e-5f)));
            if (dbIn > peakIn)
                peakIn = dbIn;
            if (dbOut > peakOut)
                peakOut = dbOut;
        }

        // Instant rise, eased fall.
        const float prevIn = fInDb[c];
        fInDb[c] = (peakIn > prevIn) ? peakIn : prevIn + (peakIn - prevIn) * 0.30f;
        const float prevOut = fOutDb[c];
        fOutDb[c] = (peakOut > prevOut) ? peakOut : prevOut + (peakOut - prevOut) * 0.30f;
    }
}

void DeEsserViewWin::ZdesRefreshAnalyzer()
{
    if (fTap && fTap->takeClearRequest())
    {
        fHistoryCount = 0;
        fSpectrumReady = false;
        for (int i = 0; i < kSpecCols; ++i)
        {
            fInDb[i] = kSpecFloorDb;
            fOutDb[i] = kSpecFloorDb;
        }
    }

    uint32_t newFrames = 0;
    if (fTap)
    {
        AnalyzerTap::Frame tmp[2048];
        for (;;)
        {
            const uint32_t n = fTap->read(tmp, 2048);
            if (n == 0)
                break;
            ZdesAppendFrames(tmp, n);
            newFrames += n;
            if (n < 2048)
                break;
        }
    }

    if (newFrames > 0)
    {
        fIdleTicks = 0;
        if (fHistoryCount >= (uint32_t)kFftSize)
        {
            ZdesComputeSpectrum();
            fSpectrumReady = true;
        }
    }
    else if (fSpectrumReady)
    {
        // No audio arriving: hold the last picture briefly, then let it
        // settle towards the floor so a paused transport does not leave a
        // frozen spectrum on screen.
        if (++fIdleTicks > kSpecHoldTicks)
        {
            bool any = false;
            for (int i = 0; i < kSpecCols; ++i)
            {
                fInDb[i] = std::max(kSpecFloorDb, fInDb[i] - 2.5f);
                fOutDb[i] = std::max(kSpecFloorDb, fOutDb[i] - 2.5f);
                if (fInDb[i] > kSpecFloorDb || fOutDb[i] > kSpecFloorDb)
                    any = true;
            }
            if (!any)
                fSpectrumReady = false;
        }
    }
}

//------------------------------------------------------------------------
// Controller plumbing
//------------------------------------------------------------------------
double DeEsserViewWin::ZdesNorm(ParamID id) const
{
    if (!fController)
        return 0.0;
    return std::clamp((double)fController->getParamNormalized(id), 0.0, 1.0);
}

double DeEsserViewWin::ZdesValueFor(ParamID id) const
{
    const double lo = minForParam(id);
    const double hi = maxForParam(id);
    return lo + (hi - lo) * ZdesNorm(id);
}

void DeEsserViewWin::ZdesPushParam(ParamID id, float normalized)
{
    if (!fController)
        return;

    normalized = std::clamp(normalized, 0.0f, 1.0f);
    fController->beginEdit(id);
    fController->setParamNormalized(id, normalized);
    fController->performEdit(id, normalized);
    fController->endEdit(id);

    if (id == kFreqId)
        fFreqHz = (float)ZdesValueFor(kFreqId);
    else if (id == kBandId)
        fBandQ = (float)ZdesValueFor(kBandId);
}

void DeEsserViewWin::ZdesPushBypass()
{
    const float value = fBypassOn ? 1.0f : 0.0f;
    if (fController)
    {
        fController->beginEdit(kBypassId);
        fController->setParamNormalized(kBypassId, value);
        fController->performEdit(kBypassId, value);
        fController->endEdit(kBypassId);
    }
}

void DeEsserViewWin::ZdesPushMode(int segment)
{
    const float value = (segment >= 1) ? 1.0f : 0.0f;
    if (fController)
    {
        fController->beginEdit(kModeId);
        fController->setParamNormalized(kModeId, value);
        fController->performEdit(kModeId, value);
        fController->endEdit(kModeId);
    }
}

void DeEsserViewWin::ZdesToggleBypass()
{
    fBypassOn = !fBypassOn;
    ZdesPushBypass();
    ZdesRedraw();
}

void DeEsserViewWin::ZdesToggleMode()
{
    const int current = (fController && fController->getParamNormalized(kModeId) >= 0.5f) ? 1 : 0;
    ZdesPushMode(1 - current);
    ZdesRedraw();
}

void DeEsserViewWin::ZdesSetSliderFromX(ParamID param, int x)
{
    const SliderSpec* spec = sliderSpec(param);
    if (!spec)
        return;

    const RectI rect = sliderRect(*spec);
    const double travel = (double)rect.w - (double)kSliderKnobW;
    double fraction = travel > 0.0
                          ? ((double)x - ((double)rect.x + kSliderKnobW / 2.0)) / travel
                          : 0.0;
    fraction = std::clamp(fraction, 0.0, 1.0);
    if (std::fabs(fraction - ZdesNorm(param)) < 1.0e-4)
        return;

    ZdesPushParam(param, (float)fraction);
    ZdesRedraw();
}

void DeEsserViewWin::ZdesNudgeSlider(ParamID param, double deltaNorm)
{
    const double value = std::clamp(ZdesNorm(param) + deltaNorm, 0.0, 1.0);
    if (std::fabs(value - ZdesNorm(param)) < 1.0e-6)
        return;
    ZdesPushParam(param, (float)value);
    ZdesRedraw();
}

//------------------------------------------------------------------------
// Editing
//------------------------------------------------------------------------
void DeEsserViewWin::ZdesStartEditing(ParamID param)
{
    if (fEditing)
    {
        if (fEditingParam == param)
            return;
        ZdesCommitEditing();
    }

    fEditing = true;
    fEditingParam = param;
    fDragParam = 0;
    fFocusParam = param;
    fEditBuffer = formatParamValue(param, ZdesValueFor(param));
    fEditCaret = fEditBuffer.size();
    fEditSelectAll = true;
    ZdesRedraw();
}

void DeEsserViewWin::ZdesCommitEditing()
{
    if (!fEditing)
        return;

    const ParamID param = fEditingParam;
    double value = 0.0;
    const bool parsed = parseParamValue(param, fEditBuffer, &value);
    if (parsed)
    {
        value = std::clamp(value, minForParam(param), maxForParam(param));
        const double range = maxForParam(param) - minForParam(param);
        const float norm = range > 0.0 ? (float)((value - minForParam(param)) / range) : 0.0f;
        ZdesPushParam(param, norm);
    }

    fEditing = false;
    fEditingParam = 0;
    fEditBuffer.clear();
    fEditSelectAll = false;
    ZdesRedraw();
}

void DeEsserViewWin::ZdesCancelEditing()
{
    if (!fEditing)
        return;

    fEditing = false;
    fEditingParam = 0;
    fEditBuffer.clear();
    fEditSelectAll = false;
    ZdesRedraw();
}

void DeEsserViewWin::ZdesInsertChar(wchar_t ch)
{
    if (!fEditing)
        return;

    if (fEditSelectAll)
    {
        fEditBuffer.clear();
        fEditCaret = 0;
        fEditSelectAll = false;
    }

    if (fEditCaret > fEditBuffer.size())
        fEditCaret = fEditBuffer.size();

    constexpr size_t kMaxEditLength = 16;
    if (fEditBuffer.size() >= kMaxEditLength)
        return;

    fEditBuffer.insert(fEditBuffer.begin() + (std::ptrdiff_t)fEditCaret, ch);
    ++fEditCaret;
    ZdesRedraw();
}

void DeEsserViewWin::ZdesCycleFocus(int direction)
{
    static const ParamID kOrder[] = {
        kBypassId, kFreqId, kBandId, kThreshId, kRatioId,
        kAttackId, kReleaseId, kMakeupId, kModeId};
    constexpr int kCount = (int)(sizeof(kOrder) / sizeof(kOrder[0]));

    int index = -1;
    for (int i = 0; i < kCount; ++i)
    {
        if (kOrder[i] == fFocusParam)
        {
            index = i;
            break;
        }
    }
    index = (index + direction + kCount) % kCount;
    fFocusParam = kOrder[index];
    ZdesRedraw();
}

//------------------------------------------------------------------------
// Interaction
//------------------------------------------------------------------------
void DeEsserViewWin::ZdesOnLButtonDown(int x, int y)
{
    // Clicking outside an active edit commits the typed value.
    if (fEditing)
    {
        const SliderSpec* editingSpec = sliderSpec(fEditingParam);
        const RectI editingRect = editingSpec ? valueRect(*editingSpec) : RectI{0, 0, 0, 0};
        if (!contains(editingRect, x, y, 4, 3))
            ZdesCommitEditing();
    }

    if (contains(kBypassRect, x, y))
    {
        fFocusParam = kBypassId;
        fDragParam = 0;
        fBypassOn = !fBypassOn;
        ZdesPushBypass();
        ZdesRedraw();
        return;
    }

    if (contains(kModeRect, x, y))
    {
        fFocusParam = kModeId;
        fDragParam = 0;
        const int segment = (x >= kModeRect.x + kModeRect.w / 2) ? 1 : 0;
        ZdesPushMode(segment);
        ZdesRedraw();
        return;
    }

    for (const SliderSpec& s : kSliders)
    {
        if (fEditing && fEditingParam == s.id && contains(valueRect(s), x, y, 4, 3))
            return; // clicking inside the active field keeps editing

        if (contains(valueRect(s), x, y, 4, 3))
        {
            ZdesStartEditing(s.id);
            return;
        }
    }

    for (const SliderSpec& s : kSliders)
    {
        if (contains(sliderRect(s), x, y))
        {
            fFocusParam = s.id;
            fDragParam = s.id;
            SetCapture(fChild);
            ZdesSetSliderFromX(s.id, x);
            ZdesRedraw();
            return;
        }
    }

    if (!fEditing)
    {
        fFocusParam = 0;
        ZdesRedraw();
    }
}

void DeEsserViewWin::ZdesOnLButtonUp(int x, int y)
{
    (void)x;
    (void)y;

    if (fDragParam != 0)
    {
        if (fChild && GetCapture() == fChild)
            ReleaseCapture();
        fDragParam = 0;
        ZdesRedraw();
    }
}

void DeEsserViewWin::ZdesOnMouseMove(int x, int y)
{
    (void)y;
    if (fDragParam != 0)
        ZdesSetSliderFromX(fDragParam, x);
}

void DeEsserViewWin::ZdesOnKeyDown(WPARAM key)
{
    if (fEditing)
    {
        switch (key)
        {
        case VK_RETURN:
            ZdesCommitEditing();
            return;

        case VK_ESCAPE:
            ZdesCancelEditing();
            return;

        case VK_TAB:
        {
            ZdesCommitEditing();
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            ZdesCycleFocus(shift ? -1 : 1);
            return;
        }

        case VK_BACK:
            if (fEditSelectAll)
            {
                fEditBuffer.clear();
                fEditCaret = 0;
                fEditSelectAll = false;
            }
            else if (fEditCaret > 0)
            {
                fEditBuffer.erase(fEditBuffer.begin() + (std::ptrdiff_t)(fEditCaret - 1));
                --fEditCaret;
            }
            ZdesRedraw();
            return;

        case VK_DELETE:
            if (fEditSelectAll)
            {
                fEditBuffer.clear();
                fEditCaret = 0;
                fEditSelectAll = false;
            }
            else if (fEditCaret < fEditBuffer.size())
            {
                fEditBuffer.erase(fEditBuffer.begin() + (std::ptrdiff_t)fEditCaret);
            }
            ZdesRedraw();
            return;

        case VK_LEFT:
            fEditCaret = fEditSelectAll ? 0 : (fEditCaret > 0 ? fEditCaret - 1 : 0);
            fEditSelectAll = false;
            ZdesRedraw();
            return;

        case VK_RIGHT:
            fEditCaret = fEditSelectAll ? fEditBuffer.size()
                                        : std::min(fEditCaret + 1, fEditBuffer.size());
            fEditSelectAll = false;
            ZdesRedraw();
            return;

        case VK_HOME:
            fEditCaret = 0;
            fEditSelectAll = false;
            ZdesRedraw();
            return;

        case VK_END:
            fEditCaret = fEditBuffer.size();
            fEditSelectAll = false;
            ZdesRedraw();
            return;

        default:
            return;
        }
    }

    if (key == VK_TAB)
    {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        ZdesCycleFocus(shift ? -1 : 1);
        return;
    }

    if (fFocusParam == kBypassId)
    {
        if (key == VK_SPACE)
            ZdesToggleBypass();
        return;
    }

    if (fFocusParam == kModeId)
    {
        if (key == VK_SPACE || key == VK_LEFT || key == VK_RIGHT)
            ZdesToggleMode();
        return;
    }

    if (!isContinuousParam(fFocusParam))
        return;

    double delta = 0.0;
    switch (key)
    {
    case VK_UP:
    case VK_RIGHT:
        delta = 0.01;
        break;
    case VK_DOWN:
    case VK_LEFT:
        delta = -0.01;
        break;
    case VK_PRIOR:
        delta = 0.10;
        break;
    case VK_NEXT:
        delta = -0.10;
        break;
    default:
        return;
    }

    ZdesNudgeSlider(fFocusParam, delta);
}

void DeEsserViewWin::ZdesOnChar(wchar_t ch)
{
    if (!fEditing || ch < 32 || ch == 127)
        return;

    ZdesInsertChar(ch);
}

void DeEsserViewWin::ZdesOnFocusChanged(bool focused)
{
    if (!focused && fEditing)
        ZdesCommitEditing();
    ZdesRedraw();
}

} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
