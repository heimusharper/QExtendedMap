cmake_minimum_required(VERSION 3.21)
project(QExtendedMap VERSION 0.1.0 LANGUAGES CXX)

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
