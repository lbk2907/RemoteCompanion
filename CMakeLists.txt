cmake_minimum_required(VERSION 3.25)
project(NVDARemoteCompanion VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(NVDA_VERSION "2025.2" CACHE STRING "NVDA version to download")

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

include(FetchContent)

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)

set(JSON_DisableEnumSerialization ON)
set(JSON_ImplicitConversions OFF)
set(JSON_Diagnostics OFF)
set(JSON_Install OFF)
set(JSON_MultipleHeaders OFF)

FetchContent_Declare(json 
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(json)

FetchContent_Declare(mbedtls
    GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git
    GIT_TAG v3.6.4
    GIT_SHALLOW TRUE
)

set(ENABLE_PROGRAMS OFF)
set(ENABLE_TESTING OFF)
set(MBEDTLS_FATAL_WARNINGS OFF)
set(INSTALL_MBEDTLS_HEADERS OFF)
set(USE_SHARED_MBEDTLS_LIBRARY OFF)
set(ENABLE_DOC OFF)
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON)


FetchContent_MakeAvailable(mbedtls)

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

# Prism is taken ready-made from its release. To use a copy that is already on the computer, configure with
# -DFETCHCONTENT_SOURCE_DIR_PRISM=<the folder its zip was extracted to>.
set(PRISM_VERSION "0.18.4")
set(PRISM_SHA256_windows_x64 623ab4d0efb00d0cd278ed9e6c79c96b60951d285bf2ba8524ce4b718d003520)
set(PRISM_SHA256_windows_arm64 174693d98330600cfdd0b67fea84846c3bee93ad48b563c1e1ae6104d47ca0c9)
set(PRISM_SHA256_linux_x64 a779b010d291f6148a2b99d4459fb92547a1715922296b4b86ee135318d1356d)
set(PRISM_SHA256_linux_arm64 29dec5692d0f7b3a95fa76da9cc92bfdc73698d0706c31d740b204967da925af)
if(WIN32)
    set(PRISM_PLATFORM windows)
else()
    set(PRISM_PLATFORM linux)
endif()
FetchContent_Declare(prism
    URL https://github.com/ethindp/prism/releases/download/v${PRISM_VERSION}/prism-${PRISM_PLATFORM}-${TARGET_ARCH}.zip
    URL_HASH SHA256=${PRISM_SHA256_${PRISM_PLATFORM}_${TARGET_ARCH}}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(prism)

add_library(prism SHARED IMPORTED)
target_include_directories(prism INTERFACE ${prism_SOURCE_DIR}/include)
if(WIN32)
    set_target_properties(prism PROPERTIES
        IMPORTED_LOCATION ${prism_SOURCE_DIR}/dynamic/release/bin/prism.dll
        IMPORTED_IMPLIB ${prism_SOURCE_DIR}/dynamic/release/lib/prism.lib
    )
else()
    set_target_properties(prism PROPERTIES
        IMPORTED_LOCATION ${prism_SOURCE_DIR}/dynamic/release/lib/libprism.so
    )
endif()

if(WIN32)
    FetchContent_Declare(nvda_controller_client
        URL https://download.nvaccess.org/releases/${NVDA_VERSION}/nvda_${NVDA_VERSION}_controllerClient.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(nvda_controller_client)
endif()

set(COMMON_SOURCES
    src/main.cpp
    src/NetworkClient.cpp
    src/ConnectionManager.cpp
    src/SSLClient.cpp
    src/Debug.cpp
    src/Speech.cpp
    src/NvdaController.cpp
    src/Audio.cpp
    src/Clipboard.cpp
    src/ConfigFile.cpp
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
    )
else()
    list(APPEND COMMON_SOURCES
        src/LinuxKeyboardGrab.cpp
    )
endif()

add_executable(nvda_remote_companion ${COMMON_SOURCES})

target_include_directories(nvda_remote_companion PRIVATE src)
target_link_libraries(nvda_remote_companion PRIVATE mbedtls mbedcrypto mbedx509 nlohmann_json::nlohmann_json prism)

target_compile_definitions(nvda_remote_companion PRIVATE
    NLOHMANN_JSON_DISABLE_ENUM_SERIALIZATION
    JSON_DISABLE_ENUM_SERIALIZATION
    JSON_USE_IMPLICIT_CONVERSIONS=0
    JSON_DIAGNOSTICS=0
    NDEBUG
    _FORTIFY_SOURCE=0
)

if(WIN32)
    target_link_libraries(nvda_remote_companion PRIVATE user32 winmm shell32 ws2_32)
    target_compile_definitions(nvda_remote_companion PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WIN32_WINNT=0x0601
    )
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    if(MSVC)
        target_link_options(nvda_remote_companion PRIVATE /DEBUG:NONE /INCREMENTAL:NO)
        set_target_properties(nvda_remote_companion PROPERTIES LINK_FLAGS_RELEASE "/SUBSYSTEM:CONSOLE")
    else()
        target_link_options(nvda_remote_companion PRIVATE -s)
    endif()
endif()

set_target_properties(nvda_remote_companion PROPERTIES
    WIN32_EXECUTABLE FALSE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    BUILD_WITH_INSTALL_RPATH ON
    INSTALL_RPATH "$ORIGIN"
)

# The program looks for these beside itself.
add_custom_command(TARGET nvda_remote_companion POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:prism> $<TARGET_FILE_DIR:nvda_remote_companion>
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${prism_SOURCE_DIR}/LICENSES
            $<TARGET_FILE_DIR:nvda_remote_companion>/prism-licenses
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${prism_SOURCE_DIR}/NOTICE
            $<TARGET_FILE_DIR:nvda_remote_companion>/prism-licenses/NOTICE
    COMMENT "Copying Prism to the binary directory"
)

if(WIN32)
    if(TARGET_ARCH STREQUAL "arm64")
        set(NVDA_ARCH_DIR "ARM64")
    else()
        set(NVDA_ARCH_DIR "x64")
    endif()
    message(STATUS "Using NVDA Controller Client from: ${NVDA_ARCH_DIR}")

    add_custom_command(TARGET nvda_remote_companion POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${nvda_controller_client_SOURCE_DIR}/${NVDA_ARCH_DIR}/nvdaControllerClient.dll
        $<TARGET_FILE_DIR:nvda_remote_companion>/nvdaControllerClient.dll
        COMMENT "Copying nvdaControllerClient.dll from ${NVDA_ARCH_DIR} to binary directory"
    )
endif()
