# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 cashboxs (original project material only)
# See ADDITIONAL_TERMS.md and THIRD_PARTY_NOTICES.md.
cmake_minimum_required(VERSION 3.24)

if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/ports/commonlibsse-ng/portfile.cmake")
    message(FATAL_ERROR "Missing bundled NG 12.1.0 overlay port. Restore ports/commonlibsse-ng/ from the complete template.")
endif()

project(TMS_ImmersiveAftermath VERSION 4.0.7.0 LANGUAGES CXX)
set(TMS_AUTHOR "cashboxs")
set(IM_BUILD_VERSION "${TMS_ImmersiveAftermath_VERSION}")
configure_file(src/IMBuildInfo.h.in "${CMAKE_CURRENT_BINARY_DIR}/im-generated/IMBuildInfo.h" @ONLY)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)

find_package(CommonLibSSE CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)

add_commonlibsse_plugin(${PROJECT_NAME}
    AUTHOR "${TMS_AUTHOR}"
    SOURCES
        src/plugin.cpp
        src/IMLogging.cpp
        src/IMSettings.cpp
        src/IMSubtitle.cpp
        src/IMBathDialogue.cpp
        src/IMBathWav.cpp
        src/IMMenu.cpp
        src/IMAftercare.cpp
        src/IMRedressHook.cpp
        src/IMOStimLocator.h
        src/IMRedressCapture.cpp
        src/IMPapyrus.cpp
        src/PCH.h
        src/IMBuildInfo.h.in
)
target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json spdlog::spdlog winmm)
target_include_directories(${PROJECT_NAME} PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/im-generated")
target_compile_definitions(${PROJECT_NAME} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(${PROJECT_NAME} PRIVATE
    "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/W4;/permissive-;/Zc:preprocessor;/utf-8>"
    "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/FI${CMAKE_CURRENT_SOURCE_DIR}/src/PCH.h>"
)

option(IM_REDRESS_CAPTURE "Enable redress interception when the OStim interface is located" ON)
set(IM_REDRESS_CAPTURE_EFFECTIVE ${IM_REDRESS_CAPTURE})
foreach(legacy_flag IN ITEMS IM_P1_OBSERVE_PACK IM_P2_CAPTURE)
    if(DEFINED ${legacy_flag})
        if(NOT ${legacy_flag})
            set(IM_REDRESS_CAPTURE_EFFECTIVE OFF)
        endif()
        message(STATUS "${legacy_flag} is deprecated; use IM_REDRESS_CAPTURE (legacy OFF still disables capture)")
    endif()
endforeach()
target_compile_definitions(${PROJECT_NAME} PRIVATE
    IM_REDRESS_CAPTURE=$<BOOL:${IM_REDRESS_CAPTURE_EFFECTIVE}>)

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ng-target-audit.txt" CONTENT
    "Configuration=$<CONFIG>\nCommonLib=$<TARGET_FILE:CommonLibSSE::CommonLibSSE>\nDefinitions=$<TARGET_PROPERTY:CommonLibSSE::CommonLibSSE,INTERFACE_COMPILE_DEFINITIONS>\nIncludes=$<TARGET_PROPERTY:CommonLibSSE::CommonLibSSE,INTERFACE_INCLUDE_DIRECTORIES>\nLinkLibraries=$<TARGET_PROPERTY:CommonLibSSE::CommonLibSSE,INTERFACE_LINK_LIBRARIES>\n")
