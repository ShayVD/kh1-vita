## NGS prototype (docs/spu2-ngs.md): a standalone test app, not part of the game.
##   cmake -S tools/ngsproto -B build/ngsproto && cmake --build build/ngsproto
cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

project(ngsproto C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "KH1 NGS test")
set(VITA_TITLEID "KHNG00001")
set(VITA_VERSION "01.00")

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -std=gnu11 -O2 -Wall")

add_executable(ngsproto main.c)
target_link_libraries(ngsproto
  SceNgsUser_stub
  SceNgs_stub
  SceAudio_stub
  SceSysmodule_stub
  SceLibKernel_stub
  SceKernelThreadMgr_stub
  SceIofilemgr_stub
  m
)

vita_create_self(ngsproto.self ngsproto)
vita_create_vpk(ngsproto.vpk ${VITA_TITLEID} ngsproto.self
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
)
