cmake_minimum_required(VERSION 3.22)
project(radio_pod C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../sdk/pod.cmake)
# World Radio: the built-in stations and world map (src/stations.c, from stations.json and
# Natural Earth by tools/make-radio-stations.py, packed), MP3 decoding with minimp3, https through the board's TLS.
# All stations (about 330 KB): the board keeps the Pod in its internal flash and runs it from there
# (port_pod_rom); the buffers, the unpacked text and the map picture are in big memory.
embrin_add_pod(radio NAME "Radio" PLACE 7 ICON icon.png STACK 32768 HEAP 1024
    SOURCES src/main.c src/stream.c src/stations.c src/map.c)
target_include_directories(radio PRIVATE src ${ROOT}/third_party/minimp3)
set_source_files_properties(src/stream.c PROPERTIES COMPILE_OPTIONS "-O2")
