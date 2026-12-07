cmake_minimum_required(VERSION 3.15.0)
project(SonoraPlay VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (MSVC AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
if (MSVC)
    # sources (translations) are UTF-8
    add_compile_options(/utf-8)
endif()

# locate packages
if (UNIX)
    find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets DBus)
    find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets DBus)
else()
    find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
    find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)
    find_package(unofficial-wintoast CONFIG REQUIRED)
endif()

find_package(OpenSSL REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(sockpp CONFIG REQUIRED)

# Shairport Library
set(LIBRARY_SOURCES lib/dnssd.cpp lib/RaopServer.cpp lib/LayerCake.cpp lib/base64.cpp 
        lib/crypto.cpp lib/HairTunes.cpp lib/AlacDecoder.cpp lib/libutils.cpp lib/RaopEndpoint.cpp
        lib/audio/AlsaAudio.cpp lib/audio/AudioPlayer.cpp lib/SuspendInhibitor.cpp lib/Networking.cpp
        lib/DmapParser.cpp lib/KeyboardHook.cpp)

# audio output: format conversion, resampler, options (the WASAPI player is lib/audio/AudioPlayer.cpp)
list(APPEND LIBRARY_SOURCES lib/audio/AudioProcessing.cpp lib/audio/Resampler.cpp lib/audio/OutputOptions.cpp)

# optional sound processing: equalizer, crossfeed, leveler
list(APPEND LIBRARY_SOURCES lib/dsp/DspChain.cpp lib/dsp/Equalizer.cpp lib/dsp/Crossfeed.cpp
        lib/dsp/Leveler.cpp lib/dsp/PeakLimiter.cpp)

# AirPlay 2 sources
set(AIRPLAY2_SOURCES lib/airplay2/Ap2Crypto.cpp lib/airplay2/Tlv8.cpp lib/airplay2/Plist.cpp
        lib/airplay2/Srp.cpp lib/airplay2/Pairing.cpp lib/airplay2/SecureChannel.cpp
        lib/airplay2/PtpClock.cpp lib/airplay2/Ap2Decoder.cpp lib/airplay2/Ap2Playback.cpp lib/airplay2/Ap2AudioSession.cpp
        lib/airplay2/AirPlay2Handler.cpp lib/airplay2/FairPlaySetup.cpp)
list(APPEND LIBRARY_SOURCES ${AIRPLAY2_SOURCES})

# FFmpeg (libavcodec, libavutil, libswresample) is needed to decode AirPlay 2 audio (AAC / ALAC)
option(SHAIRPORT_WITH_FFMPEG "Enable AirPlay 2 audio decoding with FFmpeg" ON)
set(SHAIRPORT_FFMPEG_FOUND OFF)
if (SHAIRPORT_WITH_FFMPEG)
    if (UNIX)
        find_package(PkgConfig)
        if (PkgConfig_FOUND)
            pkg_check_modules(FFMPEG IMPORTED_TARGET libavcodec libavutil libswresample)
            if (FFMPEG_FOUND)
                set(SHAIRPORT_FFMPEG_FOUND ON)
            endif()
        endif()
    else()
        # vcpkg: ffmpeg[avcodec,swresample]
        find_package(FFMPEG)
        if (FFMPEG_FOUND)
            set(SHAIRPORT_FFMPEG_FOUND ON)
        endif()
    endif()
endif()
if (SHAIRPORT_FFMPEG_FOUND)
    message(STATUS "FFmpeg found: AirPlay 2 support enabled")
elseif (SHAIRPORT_WITH_FFMPEG)
    message(WARNING "FFmpeg not found: AirPlay 2 support will be disabled")
else()
    message(STATUS "SHAIRPORT_WITH_FFMPEG is OFF: AirPlay 2 support disabled")
endif()

add_library(ShairLib STATIC ${LIBRARY_SOURCES})
if (MSVC)
    # dismiss several warnings
    target_compile_options(ShairLib PRIVATE -wd4996)
else()
    # dismiss several warnings
    target_compile_options(ShairLib PRIVATE -Wno-deprecated-declarations)
endif()
target_include_directories(ShairLib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/inc")
target_include_directories(ShairLib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/lib/Bonjour")
target_link_libraries(ShairLib PRIVATE spdlog::spdlog spdlog::spdlog_header_only)
target_link_libraries(ShairLib PUBLIC OpenSSL::SSL OpenSSL::Crypto)
if (SHAIRPORT_FFMPEG_FOUND)
    target_compile_definitions(ShairLib PRIVATE SHAIRPORT_HAS_FFMPEG=1)
    if (UNIX)
        target_link_libraries(ShairLib PUBLIC PkgConfig::FFMPEG)
    else()
        target_include_directories(ShairLib PRIVATE ${FFMPEG_INCLUDE_DIRS})
        target_link_directories(ShairLib PUBLIC ${FFMPEG_LIBRARY_DIRS})
        target_link_libraries(ShairLib PUBLIC ${FFMPEG_LIBRARIES})
    endif()
endif()
target_include_directories(ShairLib PRIVATE ${SOCKPP_INCLUDE_DIRS})
if (UNIX)
    target_link_libraries(ShairLib PRIVATE Qt${QT_VERSION_MAJOR}::DBus)
endif()

# Shairport Application
set(LOCALIZATION_SOURCES    app/localization/LanguageManager.cpp 
                            app/localization/StringIDs.cpp
                            app/localization/English.cpp
                            app/localization/Japanese.cpp
                            app/localization/German.cpp
                            app/localization/Spanish.cpp
                            app/localization/Catalan.cpp
                            app/localization/Russian.cpp)

if (UNIX)

set(SYSTEM_NATIVE_APP_SOURCES app/LinuxMultimediaStateReceiver.cpp)

else()

set(SYSTEM_NATIVE_APP_SOURCES app/WindowsMultimediaStateReceiver.cpp)

endif()

set(APP_SOURCES app/main.cpp
                app/MainDlg.cpp
                app/DacpService.cpp
                app/TimeLabel.cpp
                app/AppSettings.cpp
                app/SoundDlg.cpp
                app/UpdateChecker.cpp
                ${SYSTEM_NATIVE_APP_SOURCES}
                ${LOCALIZATION_SOURCES})

set(APP_RESOURCE res/resource.qrc)
if (MSVC)
    # include MSVS's native resource file
    set(APP_RESOURCE app/ShairportQT.rc ${APP_RESOURCE})
endif()

add_executable(SonoraPlay ${APP_SOURCES} ${APP_RESOURCE})

if (MSVC)
    message(STATUS "Build-Type: ${CMAKE_BUILD_TYPE} in folder: ${CMAKE_CURRENT_SOURCE_DIR}")
    if (CMAKE_BUILD_TYPE MATCHES ".*Rel.*")
        message(STATUS "We'll create a Windows-App")
        # this magic setting makes our app native to Windows (just for Release builds)
        # otherwise we'll create a "console" app
        set_target_properties(SonoraPlay PROPERTIES WIN32_EXECUTABLE ON)
    else()
        message(STATUS "We'll create a Console-App")
    endif()
    # C++/WinRT must use standard coroutines (C++20) to match the coroutine ABI of the Qt libraries
    set_property(TARGET SonoraPlay PROPERTY CXX_STANDARD 20)
    # dismiss several warnings
    target_compile_definitions(SonoraPlay PUBLIC _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS=1)
    target_compile_options(SonoraPlay PRIVATE -wd4996)
else()
    # dismiss several warnings
    target_compile_options(SonoraPlay PRIVATE -Wno-deprecated-declarations -Wnarrowing)
    set_target_properties(SonoraPlay PROPERTIES AUTOMOC TRUE)
endif()

target_link_libraries(SonoraPlay PRIVATE ShairLib)
# the app's version (About dialog, update check, .rc version info)
target_compile_definitions(SonoraPlay PRIVATE SONORA_VERSION="${PROJECT_VERSION}"
    SONORA_VERSION_MAJOR=${PROJECT_VERSION_MAJOR} SONORA_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    SONORA_VERSION_PATCH=${PROJECT_VERSION_PATCH})
if (UNIX)
    target_link_libraries(SonoraPlay PRIVATE asound)
endif()
target_link_libraries(SonoraPlay PRIVATE OpenSSL::SSL OpenSSL::Crypto)
target_link_libraries(SonoraPlay PRIVATE spdlog::spdlog spdlog::spdlog_header_only)
target_link_libraries(SonoraPlay PRIVATE Sockpp::sockpp-static)
if (UNIX)
    target_link_libraries(SonoraPlay PRIVATE Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::DBus)
else()
    target_link_libraries(SonoraPlay PRIVATE Qt${QT_VERSION_MAJOR}::Widgets)
    target_link_libraries(SonoraPlay PRIVATE unofficial::wintoast::wintoast)
    target_link_libraries(SonoraPlay PRIVATE windowsapp winhttp)
endif()

# Unit testing (BUILD_TESTING comes from CTest, ON by default; -DBUILD_TESTING=OFF skips the tests)
include(CTest)
if (BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    enable_testing()

    set(TEST_SOURCES    test/main.cpp 
                        test/StreamTest.cpp 
                        test/EndpointTest.cpp 
                        test/TrimTest.cpp
                        test/QueueTest.cpp
                        test/NetworkingTest.cpp
                        test/ValueTest.cpp
                        test/AirPlay2Test.cpp
                        test/AlacDecoderTest.cpp
                        test/NetworkHardeningTest.cpp
                        test/PcmToolsTest.cpp
                        test/DspTest.cpp
                        test/AudioOutputTest.cpp)

    add_executable(SonoraPlayTest ${TEST_SOURCES})

    if (MSVC)
        # dismiss several warnings
        target_compile_options(SonoraPlayTest PRIVATE -wd4996)
    else()
        # dismiss several warnings
        target_compile_options(SonoraPlayTest PRIVATE -Wno-deprecated-declarations)
    endif()
    target_link_libraries(SonoraPlayTest PRIVATE GTest::gtest GTest::gtest_main GTest::gmock GTest::gmock_main)
    target_link_libraries(SonoraPlayTest PRIVATE ShairLib)
    target_link_libraries(SonoraPlayTest PRIVATE OpenSSL::SSL OpenSSL::Crypto)
    target_link_libraries(SonoraPlayTest PRIVATE Sockpp::sockpp-static)
    target_link_libraries(SonoraPlayTest PRIVATE spdlog::spdlog spdlog::spdlog_header_only)
    if (SHAIRPORT_FFMPEG_FOUND)
        # the ALAC tests encode their test streams with FFmpeg
        target_compile_definitions(SonoraPlayTest PRIVATE SHAIRPORT_HAS_FFMPEG=1)
        if (UNIX)
            target_link_libraries(SonoraPlayTest PRIVATE PkgConfig::FFMPEG)
        else()
            target_include_directories(SonoraPlayTest PRIVATE ${FFMPEG_INCLUDE_DIRS})
        endif()
    endif()
if (UNIX)
    target_link_libraries(SonoraPlayTest PRIVATE asound)
endif()
    add_test(AllTests SonoraPlayTest)
endif()

set(CPACK_PROJECT_NAME ${PROJECT_NAME})
set(CPACK_PROJECT_VERSION ${PROJECT_VERSION})
include(CPack)

if (QT_VERSION_MAJOR EQUAL 6)
    qt_finalize_executable(SonoraPlay)
endif()