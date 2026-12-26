cmake_minimum_required(VERSION 3.22)
project(Cratewell VERSION 0.9.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static MSVC runtime, as in every LowKei Audio product: no redistributable to install.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(CW_BUILD_TESTS "Build the core tests" ON)
set(CW_JUCE_PATH "" CACHE PATH "Optional local JUCE checkout")

if(CW_JUCE_PATH)
    add_subdirectory(${CW_JUCE_PATH} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.15       # same version as the plug-in family
        GIT_SHALLOW    ON)
    FetchContent_MakeAvailable(JUCE)
endif()

add_library(cw_sqlite STATIC ThirdParty/sqlite/sqlite3.c)
target_compile_definitions(cw_sqlite PRIVATE SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0 SQLITE_THREADSAFE=1)
if(UNIX)
    target_link_libraries(cw_sqlite PUBLIC pthread m)
endif()

set(CW_CORE
    Source/Core/Sample.cpp
    Source/Core/NameParser.cpp
    Source/Core/Analysis.cpp
    Source/Core/Database.cpp
    Source/Core/Scanner.cpp
    Source/Core/Query.cpp
    Source/Core/LibraryEngine.cpp)

# Zero means "unknown" throughout and is only ever assigned exactly, so comparing with it is safe.
if(NOT MSVC)
    set_source_files_properties(${CW_CORE} Tests/CoreTests.cpp PROPERTIES COMPILE_OPTIONS -Wno-float-equal)
endif()

set(CW_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1               # the MP3 patents expired in 2017
    JUCE_REPORT_APP_USAGE=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

juce_add_gui_app(Cratewell
    PRODUCT_NAME    "Cratewell"
    COMPANY_NAME    "LowKei Audio"
    BUNDLE_ID       com.lowkei.cratewell
    ICON_BIG        "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png")
target_sources(Cratewell PRIVATE
    Source/Main.cpp
    ${CW_CORE}
    Source/Audio/MidiPreview.cpp
    Source/Audio/Player.cpp
    Source/Platform/FileDrag.cpp
    Source/UI/Theme.cpp
    Source/UI/Sidebar.cpp
    Source/UI/SampleTable.cpp
    Source/UI/PlayerPanel.cpp
    Source/UI/MainComponent.cpp)
if(WIN32)
    target_sources(Cratewell PRIVATE Source/Platform/DragOut.cpp)
    target_link_libraries(Cratewell PRIVATE ole32 shell32 uuid)
endif()
target_compile_definitions(Cratewell PRIVATE ${CW_DEFINITIONS} CW_VERSION="${PROJECT_VERSION}")
target_link_libraries(Cratewell PRIVATE cw_sqlite juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

if(CW_BUILD_TESTS)
    enable_testing()
    juce_add_console_app(CoreTests)
    target_sources(CoreTests PRIVATE Tests/CoreTests.cpp ${CW_CORE}
        Source/Audio/MidiPreview.cpp Source/Platform/FileDrag.cpp)
    if(WIN32)
        target_sources(CoreTests PRIVATE Source/Platform/DragOut.cpp)
        target_link_libraries(CoreTests PRIVATE ole32 shell32 uuid)
    endif()
    target_compile_definitions(CoreTests PRIVATE ${CW_DEFINITIONS})
    target_link_libraries(CoreTests PRIVATE cw_sqlite juce::juce_audio_formats juce::juce_dsp juce::juce_gui_basics
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    add_test(NAME CoreTests COMMAND CoreTests)
    if(WIN32)       # needs a desktop and the built app, so the workflow runs it
        add_executable(DragTest Tests/DragTest.cpp)
        target_compile_definitions(DragTest PRIVATE UNICODE _UNICODE)
        target_link_libraries(DragTest PRIVATE ole32 shell32 user32 uuid)
        set_target_properties(DragTest PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
    endif()
endif()
