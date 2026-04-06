cmake_minimum_required(VERSION 3.16)
project(voice_input LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(voice-input-daemon
    src/main.cpp
    src/audio_recorder.cpp
    src/clipboard_manager.cpp
    src/config.cpp
    src/linux_hotkey_listener.cpp
    src/process_utils.cpp
    src/text_injector.cpp
    src/transcriber.cpp
)

target_include_directories(voice-input-daemon PRIVATE src)

find_library(PORTAUDIO_LIB portaudio REQUIRED)

target_link_libraries(voice-input-daemon
    PRIVATE
        ${PORTAUDIO_LIB}
        pthread
)

install(TARGETS voice-input-daemon RUNTIME DESTINATION bin)
