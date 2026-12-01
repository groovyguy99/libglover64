cmake_minimum_required(VERSION 3.20)
project(libglover64 C CXX)
set(CMAKE_CXX_STANDARD 20)
# libglover64 is built with clang (clang-cl on Windows): the recompiled code relies on its float semantics.
set(CMAKE_C_STANDARD 11)

file(GLOB G64_GEN gen/funcs_*.c)
if(NOT G64_GEN)
  message(FATAL_ERROR "gen/ is empty: run  python tools/gen_recomp.py  first")
endif()

add_library(glover64_gen OBJECT ${G64_GEN} gen/glover64_lookup.c)
target_include_directories(glover64_gen PRIVATE third_party gen src)
target_compile_options(glover64_gen PRIVATE -fno-strict-aliasing -Wno-everything)

file(GLOB G64_SRC src/*.c)
add_library(glover64 SHARED ${G64_SRC} src/rsp/glover64_rsp.cpp src/rsp/aspMain.cpp $<TARGET_OBJECTS:glover64_gen>)
target_include_directories(glover64 PRIVATE third_party gen src third_party/librecomp_inc PUBLIC include)
target_compile_definitions(glover64 PRIVATE LIBGLOVER64_BUILD)
target_compile_options(glover64 PRIVATE -fno-strict-aliasing -Wno-unused-variable -msse4.1 /Z7)
target_compile_options(glover64_gen PRIVATE /Z7)
target_link_options(glover64 PRIVATE /DEBUG)

file(GLOB G64_TESTS tests/*.c)
foreach(t ${G64_TESTS})
  get_filename_component(n ${t} NAME_WE)
  add_executable(${n} ${t})
  target_link_libraries(${n} glover64 dbghelp)
endforeach()
