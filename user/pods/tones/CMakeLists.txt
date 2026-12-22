cmake_minimum_required(VERSION 3.22)
project(tones_pod C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/../../sdk/pod.cmake)
embrin_add_pod(tones NAME "Tones" PLACE 0 ICON icon.png SOURCES src/main.c STACK 4096 HEAP 1024)
