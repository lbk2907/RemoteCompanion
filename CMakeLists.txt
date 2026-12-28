cmake_minimum_required(VERSION 3.25)
project(RemoteCompanion)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(POLICY CMP0077)
    cmake_policy(SET CMP0077 NEW)
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} /O2 /GL /Gy /GF /Gw /favor:INTEL64")
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} /LTCG /OPT:REF /OPT:ICF /OPT:LBR /MERGE:.rdata=.text")
else()
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -Os -flto=auto -fdata-sections -ffunction-sections -march=native")
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} -flto=auto -Wl,--gc-sections -Wl,--strip-all -Wl,--strip-debug -Wl,-z,norelro")
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)

add_subdirectory(vendor)

if(CMAKE_GENERATOR_PLATFORM)
    set(TARGET_ARCH ${CMAKE_GENERATOR_PLATFORM})
else()
    set(TARGET_ARCH ${CMAKE_SYSTEM_PROCESSOR})
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Prism, which speaks for the program, has 64-bit versions only")
elseif(TARGET_ARCH MATCHES "^(ARM64|arm64|aarch64)$")
    set(TARGET_ARCH arm64)
else()
    set(TARGET_ARCH x64)
endif()

# Prism is taken ready-made. vendor/prism has it for Windows on a 64-bit Intel or AMD processor; for the other systems
# it is downloaded from the same release.
if(WIN32)
    set(PRISM_PLATFORM windows-${TARGET_ARCH})
else()
    set(PRISM_PLATFORM linux-${TARGET_ARCH})
endif()
set(PRISM_DIR ${CMAKE_CURRENT_SOURCE_DIR}/vendor/prism)
set(PRISM_BIN ${PRISM_DIR}/${PRISM_PLATFORM})
set(PRISM_LIB ${PRISM_BIN})
if(NOT EXISTS ${PRISM_BIN})
    set(PRISM_SHA256_windows-arm64 174693d98330600cfdd0b67fea84846c3bee93ad48b563c1e1ae6104d47ca0c9)
    set(PRISM_SHA256_linux-x64 a779b010d291f6148a2b99d4459fb92547a1715922296b4b86ee135318d1356d)
    set(PRISM_SHA256_linux-arm64 29dec5692d0f7b3a95fa76da9cc92bfdc73698d0706c31d740b204967da925af)
    include(FetchContent)
    FetchContent_Declare(prism
        URL https://github.com/ethindp/prism/releases/download/v0.18.4/prism-${PRISM_PLATFORM}.zip
        URL_HASH SHA256=${PRISM_SHA256_${PRISM_PLATFORM}}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(prism)
    set(PRISM_BIN ${prism_SOURCE_DIR}/dynamic/release/bin)
    set(PRISM_LIB ${prism_SOURCE_DIR}/dynamic/release/lib)
endif()

add_library(prism SHARED IMPORTED)
target_include_directories(prism INTERFACE ${PRISM_DIR}/include)
if(WIN32)
    set_target_properties(prism PROPERTIES
        IMPORTED_LOCATION ${PRISM_BIN}/prism.dll
        IMPORTED_IMPLIB ${PRISM_LIB}/prism.lib
    )
else()
    set_target_properties(prism PROPERTIES IMPORTED_LOCATION ${PRISM_LIB}/libprism.so)
endif()

set(COMMON_SOURCES
    src/main.cpp
    src/NetworkClient.cpp
    src/ConnectionManager.cpp
    src/SSLClient.cpp
    src/Debug.cpp
    src/Speech.cpp
    src/PrismVoice.cpp
    src/NvdaController.cpp
    src/Audio.cpp
    src/Clipboard.cpp
    src/ConfigFile.cpp
    src/ProfileList.cpp
    src/CommandHandler.cpp
    src/Input.cpp
    src/KeyboardState.cpp
    src/KeyboardHandler.cpp
    src/AppState.cpp
    src/MessageSender.cpp
)

if(WIN32)
    list(APPEND COMMON_SOURCES
        src/EventChecker.cpp
        src/KeyboardHook.cpp
        src/TrayIcon.cpp
        src/SapiVoice.cpp
        src/WavePlayer.cpp
        src/MainWindow.cpp
        src/ProfileDialog.cpp
        src/ShortcutDialog.cpp
        src/ShortcutListDialog.cpp
        src/VoiceDialog.cpp
        src/Dialogs.rc
        src/RemoteCompanion.manifest
    )
else()
    list(APPEND COMMON_SOURCES
        src/LinuxKeyboardGrab.cpp
    )
endif()

add_executable(remotecompanion ${COMMON_SOURCES})

# The number that Help, About shows. compiler.py makes the file when it is not there.
set(APP_VERSION "unknown")
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/VERSION)
    file(STRINGS VERSION APP_VERSION LIMIT_COUNT 1)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS VERSION)
endif()
set_source_files_properties(src/MainWindow.cpp PROPERTIES COMPILE_DEFINITIONS "APP_VERSION=\"${APP_VERSION}\"")

target_include_directories(remotecompanion PRIVATE src)
target_link_libraries(remotecompanion PRIVATE mbedtls mbedcrypto mbedx509 nlohmann_json::nlohmann_json prism)

target_compile_definitions(remotecompanion PRIVATE
    NDEBUG
    _FORTIFY_SOURCE=0
)

if(WIN32)
    target_link_libraries(remotecompanion PRIVATE user32 winmm shell32 ws2_32 ole32 sapi avrt comctl32)
    target_compile_definitions(remotecompanion PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WIN32_WINNT=0x0601
    )
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    if(MSVC)
        target_link_options(remotecompanion PRIVATE /DEBUG:NONE /INCREMENTAL:NO)
        set_target_properties(remotecompanion PROPERTIES LINK_FLAGS_RELEASE "/SUBSYSTEM:CONSOLE")
    else()
        target_link_options(remotecompanion PRIVATE -s)
    endif()
endif()

if(WIN32)
    set_target_properties(remotecompanion PROPERTIES OUTPUT_NAME RemoteCompanion)
endif()
set_target_properties(remotecompanion PROPERTIES
    WIN32_EXECUTABLE FALSE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    BUILD_WITH_INSTALL_RPATH ON
    INSTALL_RPATH "$ORIGIN"
)

# The program looks for these beside itself.
add_custom_command(TARGET remotecompanion POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:prism> $<TARGET_FILE_DIR:remotecompanion>
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PRISM_DIR}/LICENSES
            $<TARGET_FILE_DIR:remotecompanion>/prism-licenses
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PRISM_DIR}/NOTICE
            $<TARGET_FILE_DIR:remotecompanion>/prism-licenses/NOTICE
    COMMENT "Copying Prism to the binary directory"
)

if(WIN32)
    add_custom_command(TARGET remotecompanion POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/vendor/nvda/${TARGET_ARCH}/nvdaControllerClient.dll
            $<TARGET_FILE_DIR:remotecompanion>
        COMMENT "Copying NVDA's controller client to the binary directory"
    )
endif()
