cmake_minimum_required(VERSION 3.25)
project(Deadbeat VERSION 0.3.3 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Uses a local JUCE checkout if there is one, otherwise downloads the pinned release.
set(DEADBEAT_JUCE_DIR "$ENV{USERPROFILE}/.deadbeat-dev/JUCE" CACHE PATH "JUCE 8 checkout")
if(EXISTS "${DEADBEAT_JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${DEADBEAT_JUCE_DIR}" JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.15
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(DEADBEAT_ENGINE
    src/engine/AudioClips.cpp
    src/engine/Drums.cpp
    src/engine/DynamicEq.cpp
    src/engine/EffectInfo.cpp
    src/engine/Shaper.cpp
    src/engine/ShaperPresets.cpp
    src/engine/ShaperEffect.cpp
    src/engine/Effects.cpp
    src/engine/EffectsComb.cpp
    src/engine/EffectsDirt.cpp
    src/engine/EffectsMotion.cpp
    src/engine/EffectsSpace.cpp
    src/engine/EffectsTone.cpp
    src/engine/EffectsVoice.cpp
    src/engine/Engine.cpp
    src/engine/Export.cpp
    src/engine/FastAudio.cpp
    src/engine/LatencyTest.cpp
    src/engine/Loudness.cpp
    src/engine/TonalBalance.cpp
    src/engine/Mixer.cpp
    src/engine/Project.cpp
    src/engine/Recording.cpp
    src/engine/Sample.cpp
    src/engine/Song.cpp
    src/engine/SoundShape.cpp
    src/engine/EffectPicture.cpp
    src/engine/Writer.cpp
    src/engine/StreamMirror.cpp
    src/engine/Synth.cpp
    src/engine/SynthPatch.cpp
    src/engine/SynthPresets.cpp
    src/engine/TableStore.cpp
    src/engine/DrumPatterns.cpp
    src/engine/Stretch.cpp
    src/engine/Treatment.cpp
    src/engine/Comb.cpp
    src/engine/Grains.cpp
    src/assistant/Reader.cpp
    src/assistant/Doer.cpp
    src/assistant/Help.cpp
    src/engine/Wavetables.cpp
    src/SampleLibrary.cpp
    src/Updater.cpp)

set(DEADBEAT_UI
    src/MidiKeys.cpp
    src/PatchShelf.cpp
    src/ChainShelf.cpp
    src/ProjectDocument.cpp
    src/ui/Automate.cpp
    src/ui/MainStudio.cpp
    src/ui/MainAssistant.cpp
    src/ui/Assistant.cpp
    src/ui/Theme.cpp
    src/ui/HeaderBar.cpp
    src/ui/LatencyView.cpp
    src/ui/Sheets.cpp
    src/ui/DrumSheet.cpp
    src/ui/EditorView.cpp
    src/ui/PopWindow.cpp
    src/ui/SampleEditor.cpp
    src/ui/SampleBrowser.cpp
    src/ui/MixerView.cpp
    src/ui/EffectView.cpp
    src/ui/EqView.cpp
    src/ui/EffectList.cpp
    src/ui/SynthEffects.cpp
    src/ui/MeterViews.cpp
    src/ui/ShapeKnobs.cpp
    src/ui/ShaperView.cpp
    src/ui/NavBar.cpp
    src/ui/SettingsPanel.cpp
    src/ui/PatternArt.cpp
    src/ui/PatternPicker.cpp
    src/ui/PianoRoll.cpp
    src/ui/PlaylistView.cpp
    src/ui/AudioEditor.cpp
    src/ui/SynthParts.cpp
    src/ui/SynthView.cpp
    src/ui/MainComponent.cpp)

# The letters it can be written in, and what its assistant has learned
file(GLOB DEADBEAT_FONTS CONFIGURE_DEPENDS assets/fonts/*.ttf)
juce_add_binary_data(DeadbeatFonts SOURCES ${DEADBEAT_FONTS} assets/assistant.bin)
set_target_properties(DeadbeatFonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

function(deadbeat_configure target)
    target_include_directories(${target} PRIVATE src)
    target_compile_definitions(${target} PRIVATE
        JUCE_ASIO=1
        JUCE_WASAPI=1
        JUCE_DIRECTSOUND=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        DEADBEAT_VERSION="${PROJECT_VERSION}")
    target_link_libraries(${target} PRIVATE
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_cryptography
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endfunction()

juce_add_gui_app(Deadbeat PRODUCT_NAME "Deadbeat" COMPANY_NAME "Deadbeat"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png")
target_sources(Deadbeat PRIVATE
    ${DEADBEAT_ENGINE}
    ${DEADBEAT_UI}
    src/Main.cpp)
deadbeat_configure(Deadbeat)
target_link_libraries(Deadbeat PRIVATE
    DeadbeatFonts
    juce::juce_audio_utils
    juce::juce_gui_extra)

# The app looks for its drums in a folder beside it
add_custom_command(TARGET Deadbeat POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/Deadbeat Drums" "$<TARGET_FILE_DIR:Deadbeat>/Deadbeat Drums"
    VERBATIM)

juce_add_console_app(DeadbeatTests PRODUCT_NAME "DeadbeatTests")
target_sources(DeadbeatTests PRIVATE ${DEADBEAT_ENGINE} tests/Tests.cpp)
deadbeat_configure(DeadbeatTests)
target_compile_definitions(DeadbeatTests PRIVATE DEADBEAT_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/assets")

# Drives the real window without a screen, mouse or sound card
juce_add_console_app(DeadbeatUiTests PRODUCT_NAME "DeadbeatUiTests")
target_sources(DeadbeatUiTests PRIVATE ${DEADBEAT_ENGINE} ${DEADBEAT_UI} tests/UiTests.cpp)
deadbeat_configure(DeadbeatUiTests)
target_compile_definitions(DeadbeatUiTests PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(DeadbeatUiTests PRIVATE DeadbeatFonts juce::juce_audio_utils juce::juce_gui_extra)

enable_testing()
foreach(group Engine Drums Project Updates DynamicEq Meters Grains Assistant Doer Effects Effects2 Effects3 Studio Mixer Song Clips Shaper Shaper2 Shaper3 Shaper4 Presets1 Presets2 Writer Synth
              Ringing1 Ringing2 Ringing3 Mash1 Mash2 Mash3 Sounds Pictures1 Pictures2 Pictures3)
    add_test(NAME ${group} COMMAND DeadbeatTests --only ${group})
endforeach()
foreach(part 1 2 3 4)
    add_test(NAME Window${part} COMMAND DeadbeatUiTests --part ${part}/4)
endforeach()

# Compares the synth's speed with another plugin. Only built when asked for.
juce_add_console_app(DeadbeatRace PRODUCT_NAME "DeadbeatRace")
set_target_properties(DeadbeatRace PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(DeadbeatRace PRIVATE ${DEADBEAT_ENGINE} tests/Race.cpp)
deadbeat_configure(DeadbeatRace)
target_compile_definitions(DeadbeatRace PRIVATE JUCE_PLUGINHOST_VST3=1)
target_link_libraries(DeadbeatRace PRIVATE juce::juce_audio_processors)

# Tests keep whole engines on the stack
foreach(target DeadbeatTests DeadbeatUiTests)
    target_link_options(${target} PRIVATE /STACK:16777216)
endforeach()
