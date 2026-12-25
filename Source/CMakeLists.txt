# ------------------------------------------------------------------------------
#  Shared plugin code
#  An INTERFACE library holding the processor, editor, parameter and preset sources, so that the
#  plugin target and the integration tests compile exactly the same code.
# ------------------------------------------------------------------------------
add_library(zygote_tune_plugin_shared INTERFACE)

# Factory presets are embedded in the binary so the plugin never depends on installed files.
file(GLOB_RECURSE ZYGOTE_FACTORY_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/Presets/Factory/*.json")
if (ZYGOTE_FACTORY_PRESET_FILES)
    juce_add_binary_data(zygote_tune_factory_presets
        HEADER_NAME ZygoteTuneFactoryPresets.h
        NAMESPACE ZygoteTuneFactoryPresets
        SOURCES ${ZYGOTE_FACTORY_PRESET_FILES})
    set_target_properties(zygote_tune_factory_presets PROPERTIES FOLDER "ZYGOTE")
    target_link_libraries(zygote_tune_plugin_shared INTERFACE zygote_tune_factory_presets)
endif()

# The networks that read the song (docs/NEURAL_DESIGN.md), inside the plug-in: one for live singing, one for whole takes.
juce_add_binary_data(zygote_tune_models
    HEADER_NAME ZygoteTuneModels.h
    NAMESPACE ZygoteTuneModels
    SOURCES "${CMAKE_SOURCE_DIR}/ML/weights/intent-live.ztn" "${CMAKE_SOURCE_DIR}/ML/weights/intent-studio.ztn")
set_target_properties(zygote_tune_models PROPERTIES FOLDER "ZYGOTE")
target_link_libraries(zygote_tune_plugin_shared INTERFACE zygote_tune_models)

target_sources(zygote_tune_plugin_shared INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/PluginProcessor/PluginProcessor.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/PluginEditor/PluginEditor.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Parameters/ParameterLayout.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Presets/PresetManager.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/ZygoteLookAndFeel.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Controls.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Cards.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/PresetBar.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/PitchDisplay.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/NoteKeyboard.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/AnalysisPanel.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/FormantView.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/VoicePanel.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/StudioView.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/StudioInspector.cpp"
)

target_include_directories(zygote_tune_plugin_shared INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")

target_compile_definitions(zygote_tune_plugin_shared INTERFACE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    ZYGOTE_VERSION_STRING="${PROJECT_VERSION}"
)

target_link_libraries(zygote_tune_plugin_shared INTERFACE
    zygote_tune_dsp
    juce::juce_audio_utils
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# ------------------------------------------------------------------------------
#  Plugin target
# ------------------------------------------------------------------------------
juce_add_plugin(ZygoteTune
    COMPANY_NAME                "ZygoteCode"
    COMPANY_WEBSITE             "https://github.com/ZygoteCode/ZYGOTE-TUNE"
    BUNDLE_ID                   "com.zygotecode.zygotetune"
    PLUGIN_MANUFACTURER_CODE    Zygt
    PLUGIN_CODE                 ZgTn
    PRODUCT_NAME                "ZYGOTE TUNE"
    PLUGIN_NAME                 "ZYGOTE TUNE"
    DESCRIPTION                 "Vocal pitch intelligence and correction engine"
    VERSION                     "${PROJECT_VERSION}"
    FORMATS                     VST3 Standalone
    VST3_CATEGORIES             Fx Pitch Shift
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     ${ZYGOTE_COPY_PLUGIN}
    VST3_AUTO_MANIFEST          TRUE
)

target_link_libraries(ZygoteTune PRIVATE zygote_tune_plugin_shared)
set_target_properties(ZygoteTune PROPERTIES FOLDER "ZYGOTE")
