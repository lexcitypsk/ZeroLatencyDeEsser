#pragma once

//------------------------------------------------------------------------
// Shared look-and-feel for the Zero-Latency De-Esser editor.
//
// The AppKit view (DeEsserView.mm) renders from these tokens so the plugin
// sits in the same family as the Zero-Latency Limiter: the same dark panel,
// accent blue, type scale and control metrics.
//------------------------------------------------------------------------

namespace Steinberg {
namespace Vst {
namespace DeEsser {
namespace Theme {

struct Color
{
    float r, g, b, a;
};

//------------------------------------------------------------------------
// Palette (sRGB, 0..1)
//------------------------------------------------------------------------
inline constexpr Color Background       {0.110f, 0.110f, 0.122f, 1.000f}; // #1C1C1F
inline constexpr Color Card             {0.145f, 0.145f, 0.165f, 1.000f}; // #25252A
inline constexpr Color CardBorder       {1.000f, 1.000f, 1.000f, 0.080f};
inline constexpr Color TextPrimary      {1.000f, 1.000f, 1.000f, 1.000f};
inline constexpr Color TextMuted        {0.620f, 0.620f, 0.680f, 1.000f}; // #9E9EAD
inline constexpr Color TextSubtle       {0.600f, 0.600f, 0.640f, 1.000f}; // #9999A3

inline constexpr Color Accent           {0.040f, 0.518f, 1.000f, 1.000f}; // #0A84FF

// Slider rail / knob (matches the macOS track: dark rail, white knob)
inline constexpr Color Track            {0.075f, 0.075f, 0.082f, 1.000f};
inline constexpr Color TrackBorder      {1.000f, 1.000f, 1.000f, 0.060f};

// Bypass button: light Aqua bezel; accent + white text when bypassed.
inline constexpr Color ButtonFill       {0.906f, 0.906f, 0.918f, 1.000f};
inline constexpr Color ButtonBorder     {0.000f, 0.000f, 0.000f, 0.180f};
inline constexpr Color ButtonText       {0.110f, 0.110f, 0.122f, 1.000f};

// Value field while typing
inline constexpr Color FieldEditFill    {0.170f, 0.170f, 0.190f, 1.000f};

// Mode toggle (Full / Parallel)
inline constexpr Color ToggleBackground {0.060f, 0.060f, 0.070f, 1.000f};
inline constexpr Color ToggleBorder     {1.000f, 1.000f, 1.000f, 0.100f};

// Sibilance-band visualiser and live spectrum analyzer
inline constexpr Color GraphGrid        {1.000f, 1.000f, 1.000f, 0.060f};
inline constexpr Color GraphAxis        {1.000f, 1.000f, 1.000f, 0.140f};
inline constexpr Color GraphMarker      {1.000f, 1.000f, 1.000f, 0.900f};
inline constexpr Color SpectrumFillTop    {0.240f, 0.540f, 0.960f, 0.34f};
inline constexpr Color SpectrumFillBottom {0.240f, 0.540f, 0.960f, 0.02f};
inline constexpr Color SpectrumLine       {0.470f, 0.710f, 1.000f, 0.95f};
inline constexpr Color SpectrumOutLine    {1.000f, 1.000f, 1.000f, 0.92f};
inline constexpr Color CutFill            {1.000f, 0.640f, 0.180f, 0.76f};
inline constexpr Color CutDot             {1.000f, 0.660f, 0.240f, 1.000f};
inline constexpr Color BandZoneFill       {0.040f, 0.518f, 1.000f, 0.095f};
inline constexpr Color BandZoneEdge       {0.040f, 0.518f, 1.000f, 0.300f};

// Gain-reduction meter
inline constexpr Color MeterBackground  {0.050f, 0.050f, 0.060f, 1.000f};
inline constexpr Color MeterBorder      {1.000f, 1.000f, 1.000f, 0.120f};
inline constexpr Color MeterTick        {1.000f, 1.000f, 1.000f, 0.180f};
inline constexpr Color MeterGreen       {0.240f, 0.820f, 0.480f, 1.000f};
inline constexpr Color MeterAmber       {0.960f, 0.780f, 0.250f, 1.000f};
inline constexpr Color MeterRed         {0.940f, 0.330f, 0.300f, 1.000f};

//------------------------------------------------------------------------
// Type scale (points)
//------------------------------------------------------------------------
inline constexpr float TitleSize    = 13.0f;
inline constexpr float CreditSize   = 10.0f;
inline constexpr float SubtitleSize = 9.0f;
inline constexpr float LabelSize    = 9.5f;
inline constexpr float ValueSize    = 10.0f;
inline constexpr float ButtonSize   = 11.0f;
inline constexpr float ToggleSize   = 9.5f;
inline constexpr float TickSize     = 7.5f;

//------------------------------------------------------------------------
// Layout (fixed editor size, logical points)
//------------------------------------------------------------------------
inline constexpr int EditorWidth  = 560;
inline constexpr int EditorHeight = 480;
inline constexpr int Margin       = 20;
inline constexpr int ContentWidth = 520;

// Header
inline constexpr int TitleX      = 20, TitleY = 14, TitleHeight = 18;
inline constexpr int CreditGap   = 7,  CreditHeight = 18;
inline constexpr int SubtitleX   = 20, SubtitleY = 33, SubtitleWidth = 360, SubtitleHeight = 14;
inline constexpr int BypassX     = 444, BypassY = 14;
inline constexpr int BypassWidth = 96,  BypassHeight = 26, BypassRadius = 6;

// Sibilance analyzer card (detector band + live input/output spectrum)
inline constexpr int CardX      = 20, CardY = 58, CardWidth = 520, CardHeight = 152, CardRadius = 8;
inline constexpr int GraphInsetX = 14, GraphInsetTop = 30, GraphHeight = 94;
inline constexpr float GraphMinHz = 100.0f;
inline constexpr float GraphMaxHz = 20000.0f;

// Controls grid: two columns, four rows
inline constexpr int ColLeftX  = 20,  ColRightX = 288, ColWidth = 252;
inline constexpr int LabelHeight = 15, ValueHeight = 15, ValueWidth = 84;
inline constexpr int SliderHeight = 22;

inline constexpr int Row1LabelY = 222, Row1SliderY = 240;
inline constexpr int Row2LabelY = 270, Row2SliderY = 288;
inline constexpr int Row3LabelY = 318, Row3SliderY = 336;
inline constexpr int Row4LabelY = 366, Row4SliderY = 384;
inline constexpr int ToggleHeight = 24;

// Gain-reduction meter
inline constexpr int MeterLabelY  = 420;
inline constexpr int MeterX       = 20, MeterY = 438, MeterWidth = 520, MeterHeight = 22, MeterRadius = 5;
inline constexpr float MeterScaleDb = 30.0f;
inline constexpr float MeterBypassedAlpha  = 0.35f;
inline constexpr float AnalyzerBypassedAlpha = 0.55f;

} // namespace Theme
} // namespace DeEsser
} // namespace Vst
} // namespace Steinberg
