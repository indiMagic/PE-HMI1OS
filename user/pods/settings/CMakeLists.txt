cmake_minimum_required(VERSION 3.22)
project(settings_pod C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/../../sdk/pod.cmake)
# Wi-Fi settings: scan, join (screen keyboard), state, forget. The name must stay "Settings": only
# the Pod of that name may write embrin.cfg and join or forget a network.
embrin_add_pod(settings NAME "Settings" PLACE 6 ICON icon.png SOURCES src/main.c src/wifi_icons.c STACK 8192 HEAP 1024)
