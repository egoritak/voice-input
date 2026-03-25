cmake_minimum_required(VERSION 3.16)
project(AudioRecorder LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

if(APPLE)
    foreach(qt_prefix "/opt/homebrew/opt/qt@6" "/usr/local/opt/qt@6")
        if(EXISTS "${qt_prefix}")
            list(APPEND CMAKE_PREFIX_PATH "${qt_prefix}")
        endif()
    endforeach()
endif()

find_package(QT NAMES Qt6 Qt5 COMPONENTS Core Gui Widgets Network Concurrent REQUIRED)
find_package(Qt${QT_VERSION_MAJOR} COMPONENTS Core Gui Widgets Network Concurrent REQUIRED)

set(HOMEBREW_INCLUDE_HINTS /opt/homebrew/include /usr/local/include)
set(HOMEBREW_LIBRARY_HINTS /opt/homebrew/lib /usr/local/lib)

find_path(PORTAUDIO_INCLUDE_DIR
    NAMES portaudio.h
    HINTS ${HOMEBREW_INCLUDE_HINTS}
)
find_library(PORTAUDIO_LIBRARY
    NAMES portaudio
    HINTS ${HOMEBREW_LIBRARY_HINTS}
)

if(NOT PORTAUDIO_INCLUDE_DIR OR NOT PORTAUDIO_LIBRARY)
    message(FATAL_ERROR
        "PortAudio library not found. Install it with `sudo apt-get install portaudio19-dev` on Ubuntu "
        "or `brew install portaudio` on macOS."
    )
endif()

find_path(LAME_INCLUDE_DIR
    NAMES lame/lame.h
    HINTS ${HOMEBREW_INCLUDE_HINTS}
)
find_library(LAME_LIBRARY
    NAMES mp3lame
    HINTS ${HOMEBREW_LIBRARY_HINTS}
)

set(SOURCES
    main.cpp
    src/core/audiorecorder.cpp
    src/core/audioconverter.cpp
    src/core/timingtracker.cpp
    src/core/formatutils.cpp
    src/core/openaitranscriptionservice.cpp
    src/core/statusutils.cpp
    src/ui/mainwindow.cpp
)

add_executable(romans_voice_input ${SOURCES})

target_include_directories(romans_voice_input PRIVATE
    "${PORTAUDIO_INCLUDE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/src/config"
)

target_link_libraries(romans_voice_input PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::Concurrent
    "${PORTAUDIO_LIBRARY}"
)

if(LAME_INCLUDE_DIR AND LAME_LIBRARY)
    target_include_directories(romans_voice_input PRIVATE "${LAME_INCLUDE_DIR}")
    target_compile_definitions(romans_voice_input PRIVATE HAVE_LAME=1)
    target_link_libraries(romans_voice_input PRIVATE "${LAME_LIBRARY}")
    message(STATUS "LAME found: ${LAME_INCLUDE_DIR}, ${LAME_LIBRARY}")
else()
    message(WARNING "LAME not found - MP3 conversion will be disabled and WAV uploads will be used instead")
endif()

if(UNIX AND NOT APPLE)
    find_package(X11)
    if(X11_FOUND)
        target_include_directories(romans_voice_input PRIVATE "${X11_INCLUDE_DIR}")
        target_compile_definitions(romans_voice_input PRIVATE HAVE_X11_GLOBAL_HOTKEY=1)
        target_link_libraries(romans_voice_input PRIVATE "${X11_LIBRARIES}")
        message(STATUS "X11 found - enabling Linux X11 global hotkey support")
    else()
        message(WARNING "X11 development files not found - Linux global hotkeys will be disabled")
    endif()
endif()

if(APPLE)
    set_target_properties(romans_voice_input PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/mac/Info.plist"
    )

    target_link_libraries(romans_voice_input PRIVATE
        "-framework CoreGraphics"
        "-framework ApplicationServices"
        "-framework Carbon"
    )
endif()
