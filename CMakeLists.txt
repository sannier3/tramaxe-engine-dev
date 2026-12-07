cmake_minimum_required(VERSION 3.21)
project(Tramaxe VERSION 0.3.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)
option(TRAMAXE_BUILD_SAMPLES "Build the sample applications" ON)
option(TRAMAXE_D3D_DEBUG "Enable the Direct3D 11 debug layer (needs the Graphics Tools optional feature)" OFF)

set(TRAMAXE_WINDOWS_DEFINITIONS UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
set(TRAMAXE_EXPORTED_TARGETS)

# tramaxe_module(<name> [SOURCES ...] [DEPENDS ...] [SYSTEM_LIBS ...] [WINDOWS])
# Creates target tramaxe_<name>, alias Tramaxe::<Name>, public headers in engine/<name>/include.
# A module without sources is header-only (INTERFACE).
function(tramaxe_module name)
    cmake_parse_arguments(M "WINDOWS" "" "SOURCES;DEPENDS;SYSTEM_LIBS" ${ARGN})
    set(target tramaxe_${name})
    string(SUBSTRING ${name} 0 1 first)
    string(SUBSTRING ${name} 1 -1 rest)
    string(TOUPPER ${first} first)
    set(exportName ${first}${rest})
    set(includeDir ${CMAKE_CURRENT_SOURCE_DIR}/engine/${name}/include)

    if(M_SOURCES)
        add_library(${target} STATIC ${M_SOURCES})
        set(scope PUBLIC)
        if(MSVC)
            target_compile_options(${target} PRIVATE /W4 /permissive-)
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra)
        endif()
        if(M_WINDOWS)
            target_compile_definitions(${target} PRIVATE ${TRAMAXE_WINDOWS_DEFINITIONS})
        endif()
    else()
        add_library(${target} INTERFACE)
        set(scope INTERFACE)
    endif()
    add_library(Tramaxe::${exportName} ALIAS ${target})
    set_target_properties(${target} PROPERTIES EXPORT_NAME ${exportName})
    target_compile_features(${target} ${scope} cxx_std_20)
    target_include_directories(${target} ${scope}
        $<BUILD_INTERFACE:${includeDir}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
    target_link_libraries(${target} ${scope} ${M_DEPENDS} ${M_SYSTEM_LIBS})
    install(DIRECTORY ${includeDir}/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    set(TRAMAXE_EXPORTED_TARGETS ${TRAMAXE_EXPORTED_TARGETS} ${target} PARENT_SCOPE)
endfunction()

# ---- Portable modules (Windows and Linux) -------------------------------------------
tramaxe_module(core)
tramaxe_module(scene
    SOURCES engine/scene/src/Scene.cpp
    DEPENDS tramaxe_core)
tramaxe_module(physics
    SOURCES engine/physics/src/Physics.cpp
    DEPENDS tramaxe_core)

# ---- Windows modules -----------------------------------------------------------------
if(WIN32)
    tramaxe_module(platform WINDOWS
        SOURCES engine/platform/src/WindowWin32.cpp
        DEPENDS tramaxe_core)
    tramaxe_module(render WINDOWS
        SOURCES engine/render/src/D3D11Renderer.cpp engine/render/src/Shaders.hpp
        DEPENDS tramaxe_scene
        SYSTEM_LIBS d3d11 dxgi d3dcompiler d2d1 dwrite)
    if(TRAMAXE_D3D_DEBUG)
        target_compile_definitions(tramaxe_render PRIVATE TRAMAXE_D3D_DEBUG)
    endif()
    tramaxe_module(app WINDOWS
        SOURCES engine/app/src/Application.cpp
        DEPENDS tramaxe_platform tramaxe_render tramaxe_scene tramaxe_core)
endif()

# ---- Tramaxe::Engine: everything available on this platform + <tramaxe/Tramaxe.hpp> ---
add_library(tramaxe_engine INTERFACE)
add_library(Tramaxe::Engine ALIAS tramaxe_engine)
set_target_properties(tramaxe_engine PROPERTIES EXPORT_NAME Engine)
target_include_directories(tramaxe_engine INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/engine/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(tramaxe_engine INTERFACE tramaxe_core tramaxe_scene tramaxe_physics)
if(WIN32)
    target_link_libraries(tramaxe_engine INTERFACE tramaxe_platform tramaxe_render tramaxe_app)
endif()
install(DIRECTORY engine/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
list(APPEND TRAMAXE_EXPORTED_TARGETS tramaxe_engine)

# ---- Tests ------------------------------------------------------------------------------
if(BUILD_TESTING)
    add_executable(tramaxe_core_tests tests/core_tests.cpp)
    target_link_libraries(tramaxe_core_tests PRIVATE Tramaxe::Engine)
    add_test(NAME tramaxe_core_tests COMMAND tramaxe_core_tests)
    if(WIN32)
        add_executable(tramaxe_shader_tests tests/shader_tests.cpp)
        target_link_libraries(tramaxe_shader_tests PRIVATE d3dcompiler)
        target_compile_features(tramaxe_shader_tests PRIVATE cxx_std_20)
        target_include_directories(tramaxe_shader_tests PRIVATE engine/render/src)
        add_test(NAME tramaxe_shader_tests COMMAND tramaxe_shader_tests)
    endif()
endif()

# ---- Samples ----------------------------------------------------------------------------
if(WIN32 AND TRAMAXE_BUILD_SAMPLES)
    foreach(sample TronLab Minimal RenderStress)
        add_executable(${sample} WIN32 samples/${sample}/main.cpp)
        target_compile_definitions(${sample} PRIVATE ${TRAMAXE_WINDOWS_DEFINITIONS})
        target_link_libraries(${sample} PRIVATE Tramaxe::Engine)
        if(MSVC)
            target_compile_options(${sample} PRIVATE /W4 /permissive-)
        endif()
    endforeach()
endif()

# ---- Install / find_package(Tramaxe) ----------------------------------------------------
install(TARGETS ${TRAMAXE_EXPORTED_TARGETS}
    EXPORT TramaxeTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(EXPORT TramaxeTargets FILE TramaxeTargets.cmake
    NAMESPACE Tramaxe:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Tramaxe)
configure_package_config_file(cmake/TramaxeConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/TramaxeConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Tramaxe)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/TramaxeConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/TramaxeConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/TramaxeConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Tramaxe)
