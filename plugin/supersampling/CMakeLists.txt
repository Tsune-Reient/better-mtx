cmake_minimum_required(VERSION 3.20)
project(MTXSupersampling VERSION 1.1.0 LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "MTX.exe is 32-bit: build for Win32")
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(menu "${CMAKE_CURRENT_BINARY_DIR}/effects.h")
add_custom_command(OUTPUT "${menu}"
  COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/effects.py" "${menu}"
  DEPENDS effects.py ../../tools/menu_settings.py ../../tools/thpre.py
  VERBATIM)

add_library(MTXSupersampling SHARED plugin.cpp engine.cpp supersampling.cpp sharpen.cpp "${menu}")
target_compile_features(MTXSupersampling PRIVATE cxx_std_17)
target_include_directories(MTXSupersampling PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
set_target_properties(MTXSupersampling PROPERTIES PREFIX "" SUFFIX ".asi" MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MINGW)
  target_link_options(MTXSupersampling PRIVATE -static -s)
  target_link_libraries(MTXSupersampling PRIVATE d3dcompiler_47)
else()
  target_link_libraries(MTXSupersampling PRIVATE d3dcompiler)
endif()
