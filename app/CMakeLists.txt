if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(OHM_LINUX ON)
else()
    set(OHM_LINUX OFF)
endif()

juce_add_gui_app(OHMPACKS
    PRODUCT_NAME "OHMPACKS"
    COMPANY_NAME "OHMPACKS"
    BUNDLE_ID "com.ohmpacks.studio"
    VERSION ${PROJECT_VERSION}
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png"
    DOCUMENT_EXTENSIONS ohm
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "OHMPACKS uses the microphone to record vocals and instruments."
    # iPhone and iPad (ignored on desktop)
    TARGETED_DEVICE_FAMILY "1,2"
    FILE_SHARING_ENABLED TRUE           # projects and exports show up in the Files app
    DOCUMENT_BROWSER_ENABLED TRUE
    BACKGROUND_AUDIO_ENABLED TRUE       # keep playing when the screen locks
    # Standard HTTPS only (update check): exempt from export paperwork in App Store Connect.
    PLIST_TO_MERGE "<plist><dict><key>ITSAppUsesNonExemptEncryption</key><false/></dict></plist>"
    STATUS_BAR_HIDDEN TRUE
    REQUIRES_FULL_SCREEN FALSE          # iPad Split View and Slide Over
    IPHONE_SCREEN_ORIENTATIONS UIInterfaceOrientationPortrait UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS UIInterfaceOrientationPortrait UIInterfaceOrientationPortraitUpsideDown UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight)

target_sources(OHMPACKS PRIVATE
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/Session.cpp
    Source/TimelineView.cpp
    Source/PianoRoll.cpp
    Source/MixerView.cpp
    Source/TypingPanel.cpp
    Source/VocalEditors.cpp
    Source/ComposeView.cpp
    Source/AssistantView.cpp
    Source/TouchView.cpp
    Source/LiveLoopsView.cpp
    Source/EffectsView.cpp
    Source/RigView.cpp
    Source/RackView.cpp
    Source/SyncFolder.cpp
    Source/CaptureDialog.cpp
    Source/TunerView.cpp
    Source/ExportView.cpp
    Source/Platform.cpp
    Source/UpdateChecker.cpp
    Source/UpdateInstaller.cpp
    Source/SoundPacks.cpp
    Source/SoundPacksView.cpp
    Source/NaturalVoices.cpp
    Source/Mp3Encoder.cpp
    Source/Motion.cpp
    Source/SelfTest.cpp)

target_compile_definitions(OHMPACKS PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=$<BOOL:${OHM_LINUX}>   # Linux reaches GitHub (update check) through libcurl
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_USE_MP3AUDIOFORMAT=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:OHMPACKS,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:OHMPACKS,JUCE_VERSION>"
    JUCE_ASIO=0    # set to 1 when the Steinberg ASIO SDK is added (Windows low latency)
    JUCE_CONTENT_SHARING=$<BOOL:${IOS}>)  # share sheet for saves and exports on iPhone and iPad

if(IOS) # the accelerometer (shaking the angklung)
    target_sources(OHMPACKS PRIVATE Source/MotionIOS.mm)
    target_link_libraries(OHMPACKS PRIVATE "-framework CoreMotion")
endif()

if(OHM_LINUX)
    find_package(CURL REQUIRED)
    target_link_libraries(OHMPACKS PRIVATE CURL::libcurl)
endif()

target_link_libraries(OHMPACKS
    PRIVATE
        ohm_core
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_cryptography
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# The natural voices of Speak Text (cmake/OnnxRuntime.cmake). Without them the
# app builds the same and offers the formant voice only.
if(TARGET ohm_onnxruntime)
    target_link_libraries(OHMPACKS PRIVATE ohm_onnxruntime ohm_bzip2)
endif()

# Recorded instruments (sounds/, see docs/sound-packs.md) go next to the app:
# a "Sounds" folder beside the executable, or inside the macOS/iOS bundle.
set(OHM_SOUNDS_DIR "${CMAKE_SOURCE_DIR}/sounds")
if(EXISTS "${OHM_SOUNDS_DIR}/index.json")
    if(APPLE AND NOT IOS)
        set(ohm_sounds_dest "$<TARGET_BUNDLE_CONTENT_DIR:OHMPACKS>/Resources/Sounds")
    elseif(IOS)
        set(ohm_sounds_dest "$<TARGET_BUNDLE_DIR:OHMPACKS>/Sounds")
    else()
        set(ohm_sounds_dest "$<TARGET_FILE_DIR:OHMPACKS>/Sounds")
    endif()
    add_custom_command(TARGET OHMPACKS POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${OHM_SOUNDS_DIR}" "${ohm_sounds_dest}"
        COMMENT "Copying sound packs into the app")
endif()

# LAME (MP3 export) is loaded at run time from beside the app: next to the
# executable on Windows and Linux, in Contents/Frameworks on macOS, and as
# Frameworks/mp3lame.framework inside the iPhone/iPad app (embedded, not linked).
if(TARGET mp3lame AND IOS)
    add_dependencies(OHMPACKS mp3lame)
    set_target_properties(OHMPACKS PROPERTIES
        XCODE_EMBED_FRAMEWORKS mp3lame
        XCODE_EMBED_FRAMEWORKS_CODE_SIGN_ON_COPY ON
        XCODE_EMBED_FRAMEWORKS_REMOVE_HEADERS_ON_COPY ON
        XCODE_ATTRIBUTE_LD_RUNPATH_SEARCH_PATHS "@executable_path/Frameworks")
    set(ohm_lame_src "${CMAKE_SOURCE_DIR}/third_party/lame")
    add_custom_command(TARGET OHMPACKS POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:OHMPACKS>/LAME"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ohm_lame_src}/NOTICE.txt" "${ohm_lame_src}/COPYING"
                "${ohm_lame_src}/LICENSE" "${ohm_lame_src}/README" "$<TARGET_BUNDLE_DIR:OHMPACKS>/LAME/"
        COMMENT "Copying the LAME license into the app")
elseif(TARGET mp3lame)
    add_dependencies(OHMPACKS mp3lame)
    if(APPLE)
        set(ohm_lame_dest "$<TARGET_BUNDLE_CONTENT_DIR:OHMPACKS>/Frameworks")
        set(ohm_lame_docs "$<TARGET_BUNDLE_CONTENT_DIR:OHMPACKS>/Resources/LAME")
    else()
        set(ohm_lame_dest "$<TARGET_FILE_DIR:OHMPACKS>")
        set(ohm_lame_docs "$<TARGET_FILE_DIR:OHMPACKS>/LAME")
    endif()
    set(ohm_lame_src "${CMAKE_SOURCE_DIR}/third_party/lame")
    add_custom_command(TARGET OHMPACKS POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${ohm_lame_dest}" "${ohm_lame_docs}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:mp3lame>" "${ohm_lame_dest}/"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ohm_lame_src}/NOTICE.txt" "${ohm_lame_src}/COPYING"
                "${ohm_lame_src}/LICENSE" "${ohm_lame_src}/README" "${ohm_lame_docs}/"
        COMMENT "Copying the LAME library (MP3 export) and its license into the app")
endif()
