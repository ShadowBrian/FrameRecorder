cmake_minimum_required(VERSION 3.20)
project(FrameRecorder CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

# stb (header-only — stb_truetype for overlay text)
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(stb)

# OpenVR SDK (headers only; we link system libopenvr_api.so)
FetchContent_Declare(
    openvr
    GIT_REPOSITORY https://github.com/ValveSoftware/openvr.git
    GIT_TAG        v2.2.3
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(openvr)

# Parakeet ASR — built locally from vendored source
set(PARAKEET_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PARAKEET_BUILD_CLI   OFF CACHE BOOL "" FORCE)
set(PARAKEET_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(PARAKEET_SHARED      OFF CACHE BOOL "" FORCE)
set(GGML_NATIVE          OFF CACHE BOOL "" FORCE)
set(GGML_LLAMAFILE       OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/parakeet.cpp)

# Platform: Linux ARM64 (Steam Frame)
set(OPENVR_LIB "/opt/steamvr/bin/linuxarm64/libopenvr_api.so")
if(NOT EXISTS "${OPENVR_LIB}")
    message(FATAL_ERROR "libopenvr_api.so not found at ${OPENVR_LIB}")
endif()

find_library(GL_LIB   GL   PATHS /usr/lib REQUIRED)
find_library(X11_LIB  X11  PATHS /usr/lib REQUIRED)

message(STATUS "OpenVR: ${OPENVR_LIB}")

# Common sources
set(COMMON_SOURCES
    src/platform_compat.h
    src/recorder.cpp
)

# VR Overlay — runs on headset as VRApplication_Overlay
add_executable(frame_recorder_overlay
    src/main_overlay.cpp
    src/overlay_app.cpp
    ${COMMON_SOURCES}
)
target_include_directories(frame_recorder_overlay PRIVATE
    src/
    ${stb_SOURCE_DIR}
    ${openvr_SOURCE_DIR}/headers
)
target_link_libraries(frame_recorder_overlay PRIVATE
    ${OPENVR_LIB}
    ${GL_LIB} ${X11_LIB} pthread
)
target_compile_options(frame_recorder_overlay PRIVATE -Wall -Wextra -Wno-unused-parameter)

# Linux GUI — X11 control panel on desktop
add_executable(frame_recorder_gui
    src/gui_app.cpp
    ${COMMON_SOURCES}
)
target_include_directories(frame_recorder_gui PRIVATE src/)
target_link_libraries(frame_recorder_gui PRIVATE ${GL_LIB} ${X11_LIB} pthread)
target_compile_options(frame_recorder_gui PRIVATE -Wall -Wextra -Wno-unused-parameter)

# Captions runner — parakeet streaming ASR: mic → transcription → state file
add_executable(frame_recorder_captions
    src/captions_runner.cpp
)
target_include_directories(frame_recorder_captions PRIVATE
    src/
    ${CMAKE_SOURCE_DIR}/third_party/parakeet.cpp/include
)
target_link_libraries(frame_recorder_captions PRIVATE parakeet pthread)
target_compile_options(frame_recorder_captions PRIVATE -Wall -Wextra -Wno-unused-parameter)

# RPATH
set(CMAKE_INSTALL_RPATH "/opt/steamvr/bin/linuxarm64")
set(CMAKE_BUILD_RPATH   "/opt/steamvr/bin/linuxarm64")

install(TARGETS frame_recorder_overlay frame_recorder_gui frame_recorder_captions DESTINATION bin)
