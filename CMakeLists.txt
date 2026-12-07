cmake_minimum_required(VERSION 3.21)
project(Tramaxe VERSION 0.1.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)
option(TRAMAXE_BUILD_EXAMPLES "Build demo applications" ON)

add_library(tramaxe_core STATIC
    src/core/Scene.cpp
    src/core/Physics.cpp
)
add_library(Tramaxe::Core ALIAS tramaxe_core)
set_target_properties(tramaxe_core PROPERTIES EXPORT_NAME Core)
target_compile_features(tramaxe_core PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(tramaxe_core PRIVATE /W4 /EHsc /permissive-)
endif()
target_include_directories(tramaxe_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

if(WIN32)
    add_library(tramaxe_d3d11 STATIC
        src/platform/WindowWin32.cpp
        src/graphics/D3D11Renderer.cpp
    )
    add_library(Tramaxe::D3D11 ALIAS tramaxe_d3d11)
    set_target_properties(tramaxe_d3d11 PROPERTIES EXPORT_NAME D3D11)
    target_compile_features(tramaxe_d3d11 PUBLIC cxx_std_20)
    target_include_directories(tramaxe_d3d11 PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
    target_compile_definitions(tramaxe_d3d11 PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(tramaxe_d3d11 PUBLIC tramaxe_core d3d11 d3dcompiler dxgi d2d1 dwrite)
    if(MSVC)
        target_compile_options(tramaxe_d3d11 PRIVATE /W4 /EHsc /permissive-)
    endif()
endif()

add_library(tramaxe_sdk INTERFACE)
add_library(Tramaxe::SDK ALIAS tramaxe_sdk)
set_target_properties(tramaxe_sdk PROPERTIES EXPORT_NAME SDK)
target_link_libraries(tramaxe_sdk INTERFACE tramaxe_core)
if(WIN32)
    target_link_libraries(tramaxe_sdk INTERFACE tramaxe_d3d11)
endif()

if(BUILD_TESTING)
    add_executable(tramaxe_core_tests tests/core_tests.cpp)
    target_link_libraries(tramaxe_core_tests PRIVATE Tramaxe::Core)
    add_test(NAME tramaxe_core_tests COMMAND tramaxe_core_tests)
    if(WIN32)
        add_executable(tramaxe_shader_tests tests/shader_tests.cpp)
        target_link_libraries(tramaxe_shader_tests PRIVATE d3dcompiler)
        target_compile_features(tramaxe_shader_tests PRIVATE cxx_std_20)
        target_include_directories(tramaxe_shader_tests PRIVATE src/graphics)
        add_test(NAME tramaxe_shader_tests COMMAND tramaxe_shader_tests)
    endif()
endif()

if(WIN32 AND TRAMAXE_BUILD_EXAMPLES)
    add_executable(TronLab WIN32 examples/TronLab/main.cpp)
    target_compile_definitions(TronLab PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(TronLab PRIVATE Tramaxe::SDK)
    add_executable(MinimalSDK WIN32 examples/Minimal/main.cpp)
    target_compile_definitions(MinimalSDK PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(MinimalSDK PRIVATE Tramaxe::SDK)
endif()

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS tramaxe_core tramaxe_sdk
    EXPORT TramaxeTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
if(WIN32)
    install(TARGETS tramaxe_d3d11
        EXPORT TramaxeTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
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
