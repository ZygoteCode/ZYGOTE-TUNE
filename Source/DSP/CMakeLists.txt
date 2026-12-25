# ------------------------------------------------------------------------------
#  zygote_tune_dsp: the ZVIA signal-processing library. Pure C++20, no JUCE, no allocation in the
#  per-sample paths (every buffer is sized in prepare()).
# ------------------------------------------------------------------------------
add_library(zygote_tune_dsp STATIC
    Core/DspInfo.cpp
    Core/Fft.cpp
    Core/RealFft.cpp
    Core/SimdKernels.cpp
    PitchDetection/PitchAnalyzer.cpp
    PitchDetection/PolyphonyAnalyzer.cpp
    Resynthesis/PsolaShifter.cpp
    Resynthesis/LiveShifter.cpp
    Resynthesis/HarmonyVoices.cpp
    Resynthesis/SpectralShifter.cpp
    Resynthesis/HnmShifter.cpp
    HarmonicContext/BackingHarmony.cpp
    HarmonicContext/BackingListener.cpp
    HarmonicContext/KeyDetector.cpp
    HarmonicContext/Tunings.cpp
    PitchCorrection/CorrectionPlanner.cpp
    PitchCorrection/MelodyDecoder.cpp
    PitchCorrection/SongFilter.cpp
    PitchCorrection/SongKernels.cpp
    PitchCorrection/IntentDecoder.cpp
    PitchCorrection/KeyFinder.cpp
    Neural/IntentMath.cpp
    Neural/IntentNet.cpp
    Neural/TakeReader.cpp
    PitchCorrection/NoteTracker.cpp
    PitchCorrection/VibratoObserver.cpp
    Formants/FormantAnalyzer.cpp
    Formants/EnvelopeFilter.cpp
    Formants/GrainEqualiser.cpp
    Formants/LegacyEnvelopeFilter.cpp
    Studio/StudioModel.cpp
    Studio/StudioReader.cpp
    ZviaProcessor.cpp
)

target_include_directories(zygote_tune_dsp PUBLIC "${PROJECT_SOURCE_DIR}/Source")
target_compile_features(zygote_tune_dsp PUBLIC cxx_std_20)
zygote_apply_compiler_options(zygote_tune_dsp)
set_target_properties(zygote_tune_dsp PROPERTIES FOLDER "ZYGOTE")
