# CMake build (the shipped binaries are built with mingw-w64 and zig via build.sh).
cmake_minimum_required(VERSION 3.16)
project(ets2_tacho_and_more CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(
  OUTPUT ${CMAKE_CURRENT_SOURCE_DIR}/src/ui_html.h
  COMMAND Python3::Interpreter tools/embed.py ui/index.html src/ui_html.h
  DEPENDS ui/index.html tools/embed.py
  WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
add_library(ets2_tacho_and_more SHARED
  src/plugin.cpp src/model.cpp src/http_server.cpp src/platform.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ui_html.h src/ets2_tacho_and_more.def)
target_include_directories(ets2_tacho_and_more PRIVATE sdk/include src)
if(WIN32)
  target_link_libraries(ets2_tacho_and_more PRIVATE ws2_32 shell32 ole32 winmm user32)
  target_compile_definitions(ets2_tacho_and_more PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  if(MSVC)
    set_property(TARGET ets2_tacho_and_more PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
  endif()
endif()

# ETS2 Tacho and More app: the launcher (APP_KIND=1) and the standalone duplicate (APP_KIND=2)
foreach(kind 1 2)
  if(kind EQUAL 1)
    set(app ets2_tacho_and_more_launcher)
  else()
    set(app ets2_tacho_and_more_standalone)
  endif()
  add_executable(${app} src/app_main.cpp src/plugin.cpp src/model.cpp src/http_server.cpp src/platform.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui_html.h)
  target_include_directories(${app} PRIVATE sdk/include src)
  target_compile_definitions(${app} PRIVATE APP_KIND=${kind})
  if(WIN32)
    target_link_libraries(${app} PRIVATE ws2_32 shell32 ole32 winmm user32)
    target_compile_definitions(${app} PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  else()
    find_package(Threads REQUIRED)
    target_link_libraries(${app} PRIVATE Threads::Threads)
  endif()
endforeach()
