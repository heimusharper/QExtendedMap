cmake_minimum_required(VERSION 3.21)
project(QExtendedMap VERSION 0.4.0 LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Positioning)
add_library(QExtendedMapCore STATIC
    src/projection.cpp src/projection.h
    src/maptransform.cpp src/maptransform.h
    src/tilematrix.cpp src/tilematrix.h)
add_library(QExtendedMap::Core ALIAS QExtendedMapCore)
target_compile_features(QExtendedMapCore PUBLIC cxx_std_20)
target_include_directories(QExtendedMapCore PUBLIC src)
target_link_libraries(QExtendedMapCore PUBLIC Qt6::Core Qt6::Positioning)

add_executable(compare_projections examples/compare.cpp)
target_link_libraries(compare_projections PRIVATE QExtendedMap::Core)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
    add_executable(test_core tests/test_core.cpp)
    set_target_properties(test_core PROPERTIES AUTOMOC ON)
    target_link_libraries(test_core PRIVATE QExtendedMap::Core Qt6::Test)
    add_test(NAME core COMMAND test_core)
endif()

option(QEM_QUICK "Build the Qt Quick module and demo" ON)
if(QEM_QUICK)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Quick Network Concurrent)
    qt_standard_project_setup(REQUIRES 6.8)
    qt_add_qml_module(QExtendedMap STATIC
        URI QExtendedMap
        OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/QExtendedMap
        SOURCES src/quick/extendedmap.h src/quick/extendedmap.cpp
                src/quick/rastertilelayer.h src/quick/rastertilelayer.cpp
                src/quick/mapitems.h src/quick/mapitems.cpp
                src/quick/xyztilesource.h src/quick/xyztilesource.cpp)
    target_include_directories(QExtendedMap PUBLIC src/quick)
    target_link_libraries(QExtendedMap PUBLIC QExtendedMapCore Qt6::Quick
        PRIVATE Qt6::Network Qt6::Concurrent)
    qt_add_executable(map_demo examples/main.cpp)
    qt_add_resources(map_demo demo PREFIX "/" FILES examples/Main.qml)
    target_link_libraries(map_demo PRIVATE QExtendedMapplugin QExtendedMap)
endif()

if(BUILD_TESTING AND QEM_QUICK)
    qt_add_executable(test_quick tests/test_quick.cpp)
    qt_add_resources(test_quick demo_test PREFIX "/" FILES examples/Main.qml tests/Source.qml tests/Overlays.qml tests/Layers.qml)
    target_link_libraries(test_quick PRIVATE QExtendedMapplugin QExtendedMap Qt6::Test Qt6::Network)
    add_test(NAME quick COMMAND test_quick)
    set_tests_properties(quick PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_SCALE_FACTOR=1")
endif()
