# ------------------------------------------------------------------------------
#  Automated tests (Catch2 v3). DSP tests link only zygote_tune_dsp.
# ------------------------------------------------------------------------------
include(Catch)

file(GLOB ZYGOTE_UNIT_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Unit/*.cpp")

add_executable(zygote_tune_tests ${ZYGOTE_UNIT_TEST_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/Support/AllocationCounter.cpp")
target_include_directories(zygote_tune_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(zygote_tune_tests PRIVATE zygote_tune_dsp Catch2::Catch2WithMain)
zygote_apply_compiler_options(zygote_tune_tests)
set_target_properties(zygote_tune_tests PROPERTIES FOLDER "ZYGOTE")
catch_discover_tests(zygote_tune_tests DISCOVERY_MODE PRE_TEST)
