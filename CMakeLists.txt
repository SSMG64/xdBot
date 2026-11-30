cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if ("${CMAKE_SYSTEM_NAME}" STREQUAL "iOS" OR IOS)
    set(CMAKE_OSX_ARCHITECTURES "arm64")
else()
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
endif()
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(xdBot2 VERSION 1.0.0)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(${PROJECT_NAME} SHARED ${SOURCES})

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
else()
    message(STATUS "Found Geode: $ENV{GEODE_SDK}")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

# 2.2081 bindings generate iOS FMOD functions without including the FMOD header
if (("${CMAKE_SYSTEM_NAME}" STREQUAL "iOS" OR IOS) AND TARGET GeodeBindings)
    target_compile_options(GeodeBindings PRIVATE "SHELL:-include \"$ENV{GEODE_SDK}/loader/include/Geode/fmod/fmod.hpp\"")
endif()

CPMAddPackage("gh:prevter/msgpack-for-matjson#12edd5a")
CPMAddPackage("gh:prevter/sinaps#b9c3434")
CPMAddPackage("gh:maxnut/GDR-converter#71104a9")
target_link_libraries(${PROJECT_NAME} sinaps libGDR GDRconverter)

set(ECLIPSE_API_VERSION 1.9.4)
set(ECLIPSE_API_ROOT ${CMAKE_CURRENT_BINARY_DIR}/eclipse-api)
set(ECLIPSE_API_HEADER ${ECLIPSE_API_ROOT}/eclipse.eclipse-menu/include/config.hpp)

if (NOT EXISTS ${ECLIPSE_API_HEADER})
    set(ECLIPSE_API_PACKAGE ${ECLIPSE_API_ROOT}/eclipse.eclipse-menu.geode)
    foreach (ECLIPSE_API_ATTEMPT RANGE 1 3)
        file(DOWNLOAD
            https://api.geode-sdk.org/v1/mods/eclipse.eclipse-menu/versions/${ECLIPSE_API_VERSION}/download
            ${ECLIPSE_API_PACKAGE}
            STATUS ECLIPSE_API_STATUS
        )
        list(GET ECLIPSE_API_STATUS 0 ECLIPSE_API_CODE)
        if (ECLIPSE_API_CODE EQUAL 0)
            break()
        endif()
    endforeach()
    if (NOT ECLIPSE_API_CODE EQUAL 0)
        message(FATAL_ERROR "Failed to download Eclipse Menu ${ECLIPSE_API_VERSION}: ${ECLIPSE_API_STATUS}")
    endif()
    file(ARCHIVE_EXTRACT INPUT ${ECLIPSE_API_PACKAGE} DESTINATION ${ECLIPSE_API_ROOT}/eclipse.eclipse-menu)
    file(REMOVE ${ECLIPSE_API_PACKAGE})
    if (NOT EXISTS ${ECLIPSE_API_HEADER})
        message(FATAL_ERROR "Eclipse Menu ${ECLIPSE_API_VERSION} package does not contain include/config.hpp")
    endif()
endif()

target_include_directories(${PROJECT_NAME} SYSTEM BEFORE PRIVATE ${ECLIPSE_API_ROOT})

setup_geode_mod(${PROJECT_NAME})
