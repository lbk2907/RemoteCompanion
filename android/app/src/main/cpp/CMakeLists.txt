cmake_minimum_required(VERSION 3.22)
project(remotecompanion)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(POLICY CMP0077)
    cmake_policy(SET CMP0077 NEW)
endif()

set(PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../..")
set(SHARED_SRC "${PROJECT_ROOT}/src")

add_subdirectory(${PROJECT_ROOT}/vendor vendor)

add_library(remotecompanion SHARED
    AndroidBridge.cpp
    AndroidSpeech.cpp
    AndroidAudio.cpp
    AndroidClipboard.cpp

    ${SHARED_SRC}/NetworkClient.cpp
    ${SHARED_SRC}/SSLClient.cpp
    ${SHARED_SRC}/ConnectionManager.cpp
    ${SHARED_SRC}/ConfigFile.cpp
    ${SHARED_SRC}/KeyboardState.cpp
    ${SHARED_SRC}/MessageSender.cpp
    ${SHARED_SRC}/AppState.cpp
    ${SHARED_SRC}/Debug.cpp
)

target_include_directories(remotecompanion PRIVATE
    ${SHARED_SRC}
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(remotecompanion PRIVATE
    android
    log
    mbedtls mbedcrypto mbedx509
    nlohmann_json::nlohmann_json
)

target_compile_definitions(remotecompanion PRIVATE
    ANDROID
    NDEBUG
)

target_compile_options(remotecompanion PRIVATE
    $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-Os>
    $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-ffunction-sections>
    $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-fdata-sections>
    $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-fvisibility=hidden>
    $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-fvisibility-inlines-hidden>
)

target_link_options(remotecompanion PRIVATE
    $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-Wl,--gc-sections>
    $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-Wl,--exclude-libs,ALL>
    $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-Wl,--as-needed>
)
