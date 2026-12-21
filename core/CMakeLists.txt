cmake_minimum_required(VERSION 3.20)

# On a Mac host build, the floating-point std::to_chars the core uses needs
# macOS 13.3. Builds for iOS or Android set their own targets.
if(NOT CMAKE_SYSTEM_NAME AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum macOS version")
endif()

project(onlooker LANGUAGES C CXX)

# The version is written in one place, the release's tag: it is the newest
# v tag, from git. A build after the tag says how far past it it is
# (0.2.0-3-gabc1234), and -dirty with uncommitted changes. ONLOOKER_VERSION
# sets it instead, for a build outside the repository.
set(ONLOOKER_VERSION "" CACHE STRING "The core's version. Empty: from the newest v tag")
set(onlooker_version "${ONLOOKER_VERSION}")
if(NOT onlooker_version)
    execute_process(
        COMMAND git describe --tags --match "v[0-9]*" --dirty
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE onlooker_version
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    string(REGEX REPLACE "^v" "" onlooker_version "${onlooker_version}")
endif()
if(NOT onlooker_version)
    set(onlooker_version "0.0.0-unknown")
endif()
message(STATUS "Onlooker core ${onlooker_version}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(ONLOOKER_TESTS "Build the tests and the replay tool" ${PROJECT_IS_TOP_LEVEL})
option(ONLOOKER_TOOLS "Build the device tools (the encoder check on Android)" OFF)
option(ONLOOKER_SHARED "Also build libonlooker as a shared library (for Unity on Android)" OFF)
option(ONLOOKER_BUILTIN_CIPHER "Build the core's own cipher (Monocypher). Off: every link is handed its platform's" ON)

add_library(onlooker STATIC
    src/aligner.cpp
    src/alignment.cpp
    src/c_api.cpp
    src/clock.cpp
    src/head_motion.cpp
    src/json.cpp
    src/link/headset_link.cpp
    src/link/net.cpp
    src/link/packet_queue.cpp
    src/link/phone_link.cpp
    src/link/secure.cpp
    src/link_api.cpp
    src/picture.cpp
    src/pose_history.cpp
    src/protocol.cpp
    src/sound.cpp
    src/video/annexb.cpp
    src/video/packed.cpp
    src/video/settings.cpp
    src/video_api.cpp
)

# The link's cipher (onlooker_cipher). The core's own is Monocypher, as it
# comes: third_party/monocypher. A build without it holds no encryption code
# at all, and its wrapper hands each link the platform's.
if(ONLOOKER_BUILTIN_CIPHER)
    target_sources(onlooker PRIVATE
        src/link/cipher_monocypher.cpp
        third_party/monocypher/monocypher.c
        third_party/monocypher/monocypher-ed25519.c)
    set_source_files_properties(third_party/monocypher/monocypher.c third_party/monocypher/monocypher-ed25519.c
        PROPERTIES COMPILE_OPTIONS "-w")
else()
    target_sources(onlooker PRIVATE src/link/cipher_none.cpp)
endif()

# The video backends: one per OS, each behind its interface in src/video.
if(APPLE)
    target_sources(onlooker PRIVATE src/video/apple/videotoolbox_decoder.cpp src/video/no_encoder.cpp)
    target_link_libraries(onlooker PUBLIC
        "-framework VideoToolbox" "-framework CoreMedia" "-framework CoreVideo" "-framework CoreFoundation")
elseif(ANDROID)
    target_sources(onlooker PRIVATE src/video/android/mediacodec_encoder.cpp src/video/android/mediacodec_decoder.cpp)
    target_link_libraries(onlooker PUBLIC mediandk)
else()
    target_sources(onlooker PRIVATE src/video/no_decoder.cpp src/video/no_encoder.cpp)
endif()

# The link runs a thread of its own.
find_package(Threads REQUIRED)
target_link_libraries(onlooker PUBLIC Threads::Threads)

target_include_directories(onlooker
    PUBLIC include
    PRIVATE src
)
target_compile_options(onlooker PRIVATE
    $<$<CXX_COMPILER_ID:Clang,AppleClang,GNU>:-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion>
)
set_target_properties(onlooker PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(onlooker PRIVATE ONLOOKER_VERSION_STRING="${onlooker_version}")

# The shared library an engine loads (Unity's DllImport on Android). It
# exports the C API and nothing else, and carries its own C++ runtime
# (ANDROID_STL=c++_static), so it cannot clash with the app's.
if(ONLOOKER_SHARED)
    add_library(onlooker_shared SHARED src/shared.cpp)
    set_target_properties(onlooker_shared PROPERTIES
        OUTPUT_NAME onlooker
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
    if(APPLE)
        target_link_libraries(onlooker_shared PRIVATE -Wl,-force_load,$<TARGET_FILE:onlooker>
            -Wl,-exported_symbol,_onlooker_*)
        target_link_libraries(onlooker_shared PRIVATE onlooker)
    else()
        target_link_libraries(onlooker_shared PRIVATE
            -Wl,--whole-archive onlooker -Wl,--no-whole-archive
            -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/shared.map
            -Wl,--no-undefined)
        if(ANDROID)
            target_link_libraries(onlooker_shared PRIVATE mediandk log)
        endif()
        target_link_libraries(onlooker_shared PRIVATE Threads::Threads)
    endif()
endif()

if(ONLOOKER_TESTS)
    enable_testing()

    # Session logs and a headset stream recorded on the real devices.
    set(ONLOOKER_TEST_DATA "${CMAKE_CURRENT_SOURCE_DIR}/tests/data" CACHE PATH "The recordings the tests read")

    # The log replay, shared by the tool and the tests. It uses the internal
    # JSON reader and, for everything else, only the C API.
    add_library(onlooker_replay_lib STATIC tests/replay.cpp)
    target_include_directories(onlooker_replay_lib PUBLIC tests PRIVATE src)
    target_link_libraries(onlooker_replay_lib PUBLIC onlooker)

    add_executable(onlooker_replay tools/replay_main.cpp)
    target_link_libraries(onlooker_replay PRIVATE onlooker_replay_lib)

    # A file of video packets through the decoder.
    add_executable(onlooker_video_check tools/video_check.cpp tests/video_pattern.cpp)
    target_include_directories(onlooker_video_check PRIVATE tests)
    target_link_libraries(onlooker_video_check PRIVATE onlooker)

    # The stand-ins: each side of the link alone, to test the other device.
    add_executable(onlooker_fake_phone tools/fake_phone.cpp)
    target_link_libraries(onlooker_fake_phone PRIVATE onlooker)
    add_executable(onlooker_fake_headset tools/fake_headset.cpp)
    target_link_libraries(onlooker_fake_headset PRIVATE onlooker)

    add_executable(onlooker_tests
        tests/main.cpp
        tests/test_aligner.cpp
        tests/test_alignment.cpp
        tests/test_c_api.cpp
        tests/test_clock.cpp
        tests/test_json.cpp
        tests/test_link.cpp
        tests/test_maths.cpp
        tests/test_pose_history.cpp
        tests/test_protocol.cpp
        tests/test_replay.cpp
        tests/test_sound.cpp
        tests/test_decoder.cpp
        tests/test_video.cpp
        tests/video_pattern.cpp
    )
    target_include_directories(onlooker_tests PRIVATE src tests)
    target_link_libraries(onlooker_tests PRIVATE onlooker_replay_lib)
    target_compile_definitions(onlooker_tests PRIVATE ONLOOKER_TEST_DATA="${ONLOOKER_TEST_DATA}")

    # One CTest entry per group, so a failure names its part.
    foreach(group maths json clock pose_history alignment aligner protocol sound video decoder link c_api replay)
        add_test(NAME ${group} COMMAND onlooker_tests ${group})
    endforeach()
endif()

# Runs on the device itself: synthetic packed frames through the encoder,
# the packets into a file, to be decoded on a Mac with onlooker_video_check.
if(ONLOOKER_TOOLS AND ANDROID)
    add_executable(onlooker_encode_check tools/encode_check.cpp tests/video_pattern.cpp)
    target_include_directories(onlooker_encode_check PRIVATE tests)
    target_link_libraries(onlooker_encode_check PRIVATE onlooker)
endif()
