# zygote_tune_render: offline renderer / analyser driven by the Python benchmark harness (Research/Python).
add_executable(zygote_tune_render
    RenderTool/Main.cpp
    RenderTool/WavFile.cpp
)
target_link_libraries(zygote_tune_render PRIVATE zygote_tune_dsp)
target_include_directories(zygote_tune_render PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
zygote_apply_compiler_options(zygote_tune_render)
set_target_properties(zygote_tune_render PROPERTIES FOLDER "ZYGOTE")

# zygote_tune_ui_snapshot: renders the editor off-screen to a PNG (UI review without a host).
if (ZYGOTE_BUILD_PLUGIN)
    add_executable(zygote_tune_ui_snapshot UISnapshot/Main.cpp)
    target_link_libraries(zygote_tune_ui_snapshot PRIVATE zygote_tune_plugin_shared)
    set_target_properties(zygote_tune_ui_snapshot PROPERTIES FOLDER "ZYGOTE")
endif()

# zygote_tune_perf: CPU cost of the engine per quality mode (process() only).
add_executable(zygote_tune_perf PerfTool/Main.cpp)
target_link_libraries(zygote_tune_perf PRIVATE zygote_tune_dsp)
zygote_apply_compiler_options(zygote_tune_perf)
set_target_properties(zygote_tune_perf PROPERTIES FOLDER "ZYGOTE")

# zygote_tune_host: research host. Renders WAV files through any VST3 plug-in, block by block like a DAW (host tests,
# and other pitch correctors measured on the same recordings by Research/Python/run_host_comparison.py).
if (ZYGOTE_BUILD_PLUGIN)
    juce_add_console_app(zygote_tune_host PRODUCT_NAME "zygote_tune_host")
    target_sources(zygote_tune_host PRIVATE HostTool/Main.cpp)
    target_compile_definitions(zygote_tune_host PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(zygote_tune_host PRIVATE juce::juce_audio_processors juce::juce_audio_formats
                                                   juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    set_target_properties(zygote_tune_host PROPERTIES FOLDER "ZYGOTE")
endif()
