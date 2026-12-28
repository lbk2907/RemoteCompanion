# The libraries that the program for Windows and Linux and the Android app share. They are here, in the project, so
# that a build downloads nothing. Each folder's README.txt says which version it is and how to replace it.

add_library(nlohmann_json INTERFACE)
add_library(nlohmann_json::nlohmann_json ALIAS nlohmann_json)
target_include_directories(nlohmann_json INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/json/include)
target_compile_definitions(nlohmann_json INTERFACE
    JSON_DISABLE_ENUM_SERIALIZATION=1
    JSON_USE_IMPLICIT_CONVERSIONS=0
    JSON_DIAGNOSTICS=0
)

# Mbed TLS: its libraries alone.
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(INSTALL_MBEDTLS_HEADERS OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE BOOL "" FORCE)
add_subdirectory(mbedtls)
