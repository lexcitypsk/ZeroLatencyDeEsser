// VST3 Plugin Factory entry point

#include "public.sdk/source/main/pluginfactory.h"
#include "DeEsserIDs.h"
#include "DeEsserProcessor.h"
#include "DeEsserController.h"

// Static factory functions for plugin creation
static Steinberg::FUnknown* createProcessorInstance(void*) {
    return (Steinberg::FUnknown*)(void*)(new Steinberg::Vst::DeEsser::DeEsserProcessor());
}
static Steinberg::FUnknown* createControllerInstance(void*) {
    return (Steinberg::FUnknown*)(void*)(new Steinberg::Vst::DeEsser::DeEsserController());
}

#ifndef kVstVersionString
#define kVstVersionString "1.0.0"
#endif

BEGIN_FACTORY_DEF("CDXXXVI",
                  "https://example.com",
                  "support@example.com")

    DEF_CLASS2(INLINE_UID_FROM_FUID(Steinberg::Vst::DeEsser::kDeEsserProcessorFUID),
               PClassInfo::kManyInstances,
               kVstAudioEffectClass,
               "Zero-Latency De-Esser",
               Vst::kDistributable,
               "Fx/Dynamics",
               kVstVersionString,
               kVstVersionString,
               createProcessorInstance)

    DEF_CLASS2(INLINE_UID_FROM_FUID(Steinberg::Vst::DeEsser::kDeEsserControllerFUID),
               PClassInfo::kManyInstances,
               kVstComponentControllerClass,
               "Zero-Latency De-Esser Controller",
               0,
               "",
               kVstVersionString,
               kVstVersionString,
               createControllerInstance)

END_FACTORY
