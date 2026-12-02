cmake_minimum_required(VERSION 3.21)

# vcpkg installs manifest features during project(), before DuskGPU is added.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(DUSKUI_STANDALONE ON)
else()
  set(DUSKUI_STANDALONE OFF)
endif()
option(BUILD_TESTING "Build tests" ${DUSKUI_STANDALONE})
if(BUILD_TESTING)
  list(APPEND VCPKG_MANIFEST_FEATURES tests)
endif()

project(DuskUI LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DUSKUI_BUILD_DEMOS "Build the SDL demos" ${PROJECT_IS_TOP_LEVEL})
option(DUSKUI_BUILD_STYLE_CREATOR "Build the visual style creator" ${PROJECT_IS_TOP_LEVEL})

add_subdirectory(external/duskgpu)
add_library(duskui_ui STATIC src/ui.cpp src/ui_json.cpp src/json_value.cpp)
add_library(DuskUI::UI ALIAS duskui_ui)
target_include_directories(duskui_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(duskui_ui PUBLIC cxx_std_20)
target_link_libraries(duskui_ui PUBLIC DuskGPU::DuskGPU)
target_compile_definitions(duskui_ui PRIVATE $<$<CONFIG:Debug>:SHOW_DEBUG_OUTLINES>)

if(DUSKUI_BUILD_DEMOS OR BUILD_TESTING)
  add_library(duskui_demo_views STATIC src/demo/views.cpp)
  target_link_libraries(duskui_demo_views PUBLIC duskui_ui)
endif()

if(DUSKUI_BUILD_DEMOS)
  function(duskui_demo name scenario)
    add_executable(${name} src/demo/sdl_main.cpp)
    target_compile_definitions(${name} PRIVATE DUSKUI_SCENARIO=${scenario} DUSKUI_ASSET_ROOT="${CMAKE_CURRENT_SOURCE_DIR}" DUSKUI_SPRITE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/assets/sprites")
    target_link_libraries(${name} PRIVATE duskui_demo_views)
  endfunction()
  duskui_demo(duskui_demo 0)
  duskui_demo(duskui_basic_window 0)
  duskui_demo(duskui_scrollable_inventory 1)
  duskui_demo(duskui_multiple_views 2)
  duskui_demo(duskui_alignment_gallery 3)
  duskui_demo(duskui_input_demo 4)
endif()

if(DUSKUI_BUILD_STYLE_CREATOR)
  add_executable(duskui_style_creator src/style_creator/sdl_main.cpp)
  target_compile_definitions(duskui_style_creator PRIVATE
    DUSKUI_ASSET_ROOT="${CMAKE_CURRENT_SOURCE_DIR}"
    DUSKUI_SPRITE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/assets/sprites")
  target_include_directories(duskui_style_creator PRIVATE src)
  target_link_libraries(duskui_style_creator PRIVATE duskui_ui)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(duskui_tests tests/ui_tests.cpp)
  target_compile_definitions(duskui_tests PRIVATE
    DUSKUI_TEST_ASSET_ROOT="${CMAKE_CURRENT_SOURCE_DIR}"
    DUSKUI_TEST_SPRITE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/assets/sprites")
  target_link_libraries(duskui_tests PRIVATE duskui_demo_views)
  target_include_directories(duskui_tests PRIVATE src)
  add_test(NAME duskui_core COMMAND duskui_tests)
  set_tests_properties(duskui_core PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
