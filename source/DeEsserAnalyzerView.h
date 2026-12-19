#pragma once

#import <Cocoa/Cocoa.h>

#include "DeEsserAnalyzer.h"

// Native AppKit card showing the detector band and the live input/output
// spectrum. Reads frames from the controller's lock-free AnalyzerTap and
// performs the FFT on the UI thread, so audio processing stays zero-latency.
@interface ZDAnalyzerView : NSView
@property (nonatomic, assign) float freqHz;
@property (nonatomic, assign) float bandQ;
@property (nonatomic, readonly) BOOL spectrumReady;
- (instancetype)initWithFrame:(NSRect)frame tap:(Steinberg::Vst::DeEsser::AnalyzerTap*)tap;
- (void)refreshAnalyzer;
- (float)inputDbAtFrequency:(float)hz;
- (float)outputDbAtFrequency:(float)hz;
@end
