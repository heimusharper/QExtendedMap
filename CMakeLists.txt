cmake_minimum_required(VERSION 3.21)
project(QExtendedMap VERSION 0.7.0 LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Positioning)
add_library(QExtendedMapCore STATIC
    src/projprojection.cpp src/projprojection.h
    src/projection.cpp src/projection.h
    src/maptransform.cpp src/maptransform.h
    src/tilematrix.cpp src/tilematrix.h)
add_library(QExtendedMap::Core ALIAS QExtendedMapCore)
target_compile_features(QExtendedMapCore PUBLIC cxx_std_20)
target_include_directories(QExtendedMapCore PUBLIC src)
target_link_libraries(QExtendedMapCore PUBLIC Qt6::Core Qt6::Positioning)

option(QEM_PROJ "Enable custom CRS via PROJ" ON)
if(QEM_PROJ)
    find_path(PROJ_INCLUDE_DIR proj.h REQUIRED)
    find_library(PROJ_LIBRARY proj REQUIRED)
    target_include_directories(QExtendedMapCore PRIVATE ${PROJ_INCLUDE_DIR})
    target_link_libraries(QExtendedMapCore PRIVATE ${PROJ_LIBRARY})
    target_compile_definitions(QExtendedMapCore PUBLIC QEM_PROJ)
    set(QEM_PROJ_DATA "" CACHE PATH "Optional directory containing proj.db")
    if(QEM_PROJ_DATA)
        target_compile_definitions(QExtendedMapCore PRIVATE QEM_PROJ_DATA="${QEM_PROJ_DATA}")
    endif()
endif()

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
    find_package(Qt6 6.8 REQUIRED COMPONENTS Quick Network Concurrent Xml)
    find_package(SQLite3 REQUIRED)
    qt_standard_project_setup(REQUIRES 6.8)
    qt_add_qml_module(QExtendedMap STATIC
        URI QExtendedMap
        OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/QExtendedMap
        SOURCES src/quick/extendedmap.h src/quick/extendedmap.cpp
                src/quick/rastertilelayer.h src/quick/rastertilelayer.cpp
                src/quick/rasterwarp.h src/quick/rasterwarp.cpp
                src/quick/mapitems.h src/quick/mapitems.cpp
                src/quick/geotiffsource.h src/quick/geotiffsource.cpp
                src/quick/tilesources.h src/quick/tilesources.cpp src/quick/capabilities.cpp
                src/quick/xyztilesource.h src/quick/xyztilesource.cpp)
    target_include_directories(QExtendedMap PUBLIC src/quick)
    target_link_libraries(QExtendedMap PUBLIC QExtendedMapCore Qt6::Quick
        PRIVATE Qt6::Network Qt6::Xml Qt6::Concurrent SQLite::SQLite3)
    find_package(TIFF QUIET)
    find_path(GEOTIFF_INCLUDE_DIR geotiff.h PATH_SUFFIXES geotiff)
    find_library(GEOTIFF_LIBRARY geotiff)
    set(geotiff_available OFF)
    if(QEM_PROJ AND TIFF_FOUND AND GEOTIFF_INCLUDE_DIR AND GEOTIFF_LIBRARY)
        set(geotiff_available ON)
    endif()
    option(QEM_GEOTIFF "Enable GeoTIFF sources via libgeotiff and PROJ" ${geotiff_available})
    if(QEM_GEOTIFF AND QEM_PROJ)
        if(NOT geotiff_available)
            message(FATAL_ERROR "QEM_GEOTIFF requires libtiff and libgeotiff development packages")
        endif()
        target_include_directories(QExtendedMap PRIVATE ${GEOTIFF_INCLUDE_DIR})
        target_link_libraries(QExtendedMap PRIVATE TIFF::TIFF ${GEOTIFF_LIBRARY})
        target_compile_definitions(QExtendedMap PUBLIC QEM_GEOTIFF)
    endif()
    set(DEMO_PROVIDERS examples/providers.h examples/providers.cpp)
    qt_add_executable(map_demo examples/main.cpp ${DEMO_PROVIDERS})
    qt_add_resources(map_demo demo PREFIX "/" FILES examples/RGB.byte.tif examples/Rasterio-LICENSE.txt examples/yandex.png examples/Main.qml)
    target_link_libraries(map_demo PRIVATE QExtendedMapplugin QExtendedMap Qt6::Network)
endif()

if(BUILD_TESTING AND QEM_QUICK)
    qt_add_executable(test_quick tests/test_quick.cpp ${DEMO_PROVIDERS})
    qt_add_resources(test_quick demo_test PREFIX "/" FILES examples/RGB.byte.tif examples/yandex.png examples/Main.qml tests/Source.qml tests/Overlays.qml tests/Layers.qml tests/Sources.qml)
    target_link_libraries(test_quick PRIVATE QExtendedMapplugin QExtendedMap Qt6::Test Qt6::Network SQLite::SQLite3)
    add_test(NAME quick COMMAND test_quick)
    set_tests_properties(quick PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_SCALE_FACTOR=1")
endif()
