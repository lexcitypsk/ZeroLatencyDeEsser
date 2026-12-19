cmake_minimum_required(VERSION 3.25.0)
project(DeEsser VERSION 1.0.0)

# Set up C++ standard
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(ZDESS_MIN_MACOS "11.0" CACHE STRING "Minimum supported macOS")
set(CMAKE_OSX_DEPLOYMENT_TARGET "${ZDESS_MIN_MACOS}" CACHE STRING "Minimum macOS version" FORCE)
set(ZDESS_ARCHS "x86_64;arm64" CACHE STRING "Architectures to build (universal by default)")
set(CMAKE_OSX_ARCHITECTURES "${ZDESS_ARCHS}")

# VST3 SDK location. Pass -DVST3SDK_ROOT=/path/to/vst3sdk, set the
# VST3SDK_ROOT environment variable, or check the SDK out next to this
# project as ../vst3sdk-master (the default).
set(VST3SDK_ROOT "$ENV{VST3SDK_ROOT}" CACHE PATH "VST3 SDK root")
if(NOT VST3SDK_ROOT)
    set(VST3SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../vst3sdk-master" CACHE PATH "VST3 SDK root" FORCE)
endif()
if(NOT EXISTS "${VST3SDK_ROOT}/public.sdk")
    message(FATAL_ERROR
        "VST3 SDK not found at ${VST3SDK_ROOT}. "
        "Pass -DVST3SDK_ROOT=/path/to/vst3sdk or set the VST3SDK_ROOT environment variable.")
endif()

# Enable VST3 SDK - process the SDK source to create base/sdk targets
# Disable parts we don't need
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF)
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF)

# Include VST3 SDK as subdirectory to create base/pluginterfaces/sdk targets
add_subdirectory(${VST3SDK_ROOT} ${CMAKE_BINARY_DIR}/vst3sdk-build EXCLUDE_FROM_ALL)

# Plugin source (VST3 + native AppKit editor view)
set(PLUGIN_SOURCES
    source/DeEsserProcessor.cpp
    source/DeEsserProcessor.h
    source/DeEsserController.cpp
    source/DeEsserController.h
    source/DeEsserView.mm
    source/DeEsserView.h
    source/DeEsserAnalyzerView.h
    source/DeEsserTheme.h
    source/DeEsserAnalyzer.h
    source/DeEsserIDs.h
    source/PluginFactory.cpp
    ${VST3SDK_ROOT}/public.sdk/source/main/macmain.cpp
)

# Create VST3 plugin target
add_library(DeEsser MODULE ${PLUGIN_SOURCES})

# Include directories - SDK_ROOT for headers
target_include_directories(DeEsser PRIVATE ${VST3SDK_ROOT})

# Link against SDK targets
target_link_libraries(DeEsser PRIVATE sdk sdk_common pluginterfaces base)

# macOS settings
if(APPLE)
    target_link_libraries(DeEsser PRIVATE "-framework Cocoa" "-framework CoreFoundation")
    set_source_files_properties(source/DeEsserView.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    set_target_properties(DeEsser PROPERTIES
        BUNDLE TRUE
        SUFFIX ".vst3"
        BUNDLE_EXTENSION "vst3"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/VST3"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "com.example.deesser"
        XCODE_ATTRIBUTE_WRAPPER_EXTENSION "vst3"
    )

    # The Xcode-generated Info.plist has empty identity fields and the wrong
    # package type; fix them and re-sign ad-hoc so hosts accept the bundle.
    add_custom_command(TARGET DeEsser POST_BUILD
        COMMAND /usr/bin/python3 "${CMAKE_SOURCE_DIR}/source/fix_vst3_plist.py" "$<TARGET_BUNDLE_DIR:DeEsser>" "${ZDESS_MIN_MACOS}"
        COMMAND codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:DeEsser>"
        COMMENT "Fixing VST3 Info.plist and signing"
    )
endif()

# Install to user plugins folder
install(TARGETS DeEsser DESTINATION "$ENV{HOME}/Library/Audio/Plug-Ins/VST3")

# Standalone DSP regression test (does not need a DAW)
add_executable(deesser_dsp_test
    tests/dsp_test.cpp
    source/DeEsserProcessor.cpp
)
target_include_directories(deesser_dsp_test PRIVATE ${VST3SDK_ROOT} ${CMAKE_SOURCE_DIR}/source)
target_link_libraries(deesser_dsp_test PRIVATE sdk sdk_common pluginterfaces base)
if(APPLE)
    target_link_libraries(deesser_dsp_test PRIVATE "-framework Cocoa")
endif()

# Editor preview + UI regression harness (builds and drives the AppKit view
# off-screen, writes PNGs, checks UI <-> controller sync).
if(APPLE)
    add_executable(deesser_ui_preview
        tests/ui_preview.mm
        source/DeEsserView.mm
        source/DeEsserController.cpp
        source/DeEsserProcessor.cpp
    )
    target_include_directories(deesser_ui_preview PRIVATE ${VST3SDK_ROOT} ${CMAKE_SOURCE_DIR}/source)
    target_link_libraries(deesser_ui_preview PRIVATE sdk sdk_common pluginterfaces base
        "-framework Cocoa" "-framework CoreFoundation")
    set_source_files_properties(tests/ui_preview.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
endif()

# Audio Unit v2 support (Xcode generator only)
set(SMTG_CODE_SIGN_IDENTITY_MAC "-" CACHE STRING "Ad-hoc code signing identity" FORCE)
# Audio Unit v2 wrapper.
#
# Built directly with the active compiler instead of going through the SDK's
# Xcode-only helper: that helper shells out to `xcodebuild`, which refuses
# deployment targets below its own minimum. A plain CMake target lets us build
# for macOS 11.0 with the current SDK.
if(APPLE AND SMTG_ENABLE_AUV2_BUILDS)
    set(AUSDK_DIR "${VST3SDK_ROOT}/external.apple.audiounitsdk")
    file(GLOB AUSDK_SOURCES "${AUSDK_DIR}/src/AudioUnitSDK/*.cpp")

    add_library(zess_audiounitsdk STATIC ${AUSDK_SOURCES})
    target_include_directories(zess_audiounitsdk PUBLIC "${AUSDK_DIR}/include")
    # AudioUnitSDK 1.4 uses std::expected, so it needs C++23.
    set_target_properties(zess_audiounitsdk PROPERTIES
        CXX_STANDARD 23
        CXX_STANDARD_REQUIRED ON
    )
    target_link_libraries(zess_audiounitsdk PUBLIC
        "-framework AudioToolbox"
        "-framework CoreAudio"
        "-framework CoreMIDI"
        "-framework Carbon"
        "-framework Cocoa"
    )

    add_library(DeEsser_AU MODULE
        "${VST3SDK_ROOT}/public.sdk/source/vst/auwrapper/aucocoaview.mm"
        "${VST3SDK_ROOT}/public.sdk/source/vst/auwrapper/auwrapper.mm"
        "${VST3SDK_ROOT}/public.sdk/source/vst/auwrapper/NSDataIBStream.mm"
    )
    set_target_properties(DeEsser_AU PROPERTIES
        BUNDLE TRUE
        BUNDLE_EXTENSION "component"
        OUTPUT_NAME "DeEsser"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/VST3"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/source/au-info.plist"
        XCODE_ATTRIBUTE_GENERATE_PKGINFO_FILE "YES"
        # Apple AudioUnitSDK (1.4+) needs C++23 (<expected>, concepts)
        CXX_STANDARD 23
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS ON
    )
    target_compile_definitions(DeEsser_AU PRIVATE
        SMTG_AUCocoaUIBase_CLASS_NAME=ZEssAUCocoaUIBase
        SMTG_AUWRAPPER_USES_AUSDK
        CA_USE_AUDIO_PLUGIN_ONLY=0
    )
    target_link_libraries(DeEsser_AU PRIVATE
        sdk_hosting
        zess_audiounitsdk
        "-framework AudioUnit"
        "-framework CoreMIDI"
        "-framework AudioToolbox"
        "-framework CoreFoundation"
        "-framework Carbon"
        "-framework Cocoa"
        "-framework CoreAudio"
    )
    add_dependencies(DeEsser_AU DeEsser)
    # Re-link (and therefore re-run the POST_BUILD bundling step below)
    # whenever the embedded VST3 binary changes.
    set_property(TARGET DeEsser_AU APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:DeEsser>")

    set(AU_BUNDLE "$<TARGET_BUNDLE_DIR:DeEsser_AU>")
    add_custom_command(TARGET DeEsser_AU POST_BUILD
        COMMAND /bin/mkdir -p "${AU_BUNDLE}/Contents/Resources"
        COMMAND /bin/rm -rf "${AU_BUNDLE}/Contents/Resources/plugin.vst3"
        COMMAND /usr/bin/ditto "$<TARGET_BUNDLE_DIR:DeEsser>"
                "${AU_BUNDLE}/Contents/Resources/plugin.vst3"
        COMMAND /usr/bin/codesign --force --deep --sign - "${AU_BUNDLE}"
        COMMAND /bin/mkdir -p "$ENV{HOME}/Library/Audio/Plug-Ins/Components"
        COMMAND /bin/rm -rf
                "$ENV{HOME}/Library/Audio/Plug-Ins/Components/DeEsser.component"
        COMMAND /bin/cp -Rpf "${AU_BUNDLE}"
                "$ENV{HOME}/Library/Audio/Plug-Ins/Components/"
        COMMENT "Bundling VST3 into AU and signing"
    )
endif()
