cmake_minimum_required(VERSION 3.16)

project(pitchsafe LANGUAGES CXX)

set(SOUNDTOUCH_DIR ${CMAKE_CURRENT_SOURCE_DIR}/soundtouch)
set(SOUNDTOUCH_SOURCES
    ${SOUNDTOUCH_DIR}/AAFilter.cpp
    ${SOUNDTOUCH_DIR}/FIFOSampleBuffer.cpp
    ${SOUNDTOUCH_DIR}/FIRFilter.cpp
    ${SOUNDTOUCH_DIR}/InterpolateCubic.cpp
    ${SOUNDTOUCH_DIR}/InterpolateLinear.cpp
    ${SOUNDTOUCH_DIR}/InterpolateShannon.cpp
    ${SOUNDTOUCH_DIR}/PeakFinder.cpp
    ${SOUNDTOUCH_DIR}/RateTransposer.cpp
    ${SOUNDTOUCH_DIR}/SoundTouch.cpp
    ${SOUNDTOUCH_DIR}/TDStretch.cpp
    ${SOUNDTOUCH_DIR}/cpu_detect_x86.cpp
)

add_library(soundtouch STATIC ${SOUNDTOUCH_SOURCES})
target_include_directories(soundtouch PUBLIC
    ${SOUNDTOUCH_DIR}/include
    ${SOUNDTOUCH_DIR}
)
target_compile_definitions(soundtouch PUBLIC
    SOUNDTOUCH_INTEGER_SAMPLES=1
    SOUNDTOUCH_DISABLE_X86_OPTIMIZATIONS=1
)
target_compile_options(soundtouch PRIVATE -O3 -w)
target_compile_features(soundtouch PUBLIC cxx_std_17)

add_library(pitchsafe STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/PitchSafeProcessor.cpp
)
target_include_directories(pitchsafe PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(pitchsafe PUBLIC soundtouch)
target_compile_features(pitchsafe PUBLIC cxx_std_17)
