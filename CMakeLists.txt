cmake_minimum_required(VERSION 3.10)

project(DuskUI)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_subdirectory(external/duskgpu)

add_library(duskui_ui STATIC src/ui.cpp)
target_include_directories(duskui_ui
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(duskui_ui PUBLIC DuskGPU::DuskGPU)

add_executable(duskui_demo src/demo/sdl_main.cpp)
target_link_libraries(duskui_demo PRIVATE duskui_ui)

# add_executable(duskui_builder
#     examples/builder/main.cpp
#     examples/builder/project.cpp)
# target_link_libraries(duskui_builder PRIVATE duskui_ui)
