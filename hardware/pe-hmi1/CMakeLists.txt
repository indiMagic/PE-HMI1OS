cmake_minimum_required(VERSION 3.22)
project(embrinos_pe_hmi1 C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(K ${CMAKE_CURRENT_SOURCE_DIR}/../../kernel)
set(T ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party)

file(GLOB DAVE2D_SOURCES ${T}/dave2d/src/*.c)
add_executable(embrinos
    src/startup.c
    src/main.c
    src/board.c
    src/sdram.c
    src/display.c
    src/emmc.c
    src/store.c
    src/usbh.c
    src/fastmem.c
    src/dave_port.c
    src/gfx2d.c
    src/audio.c
    src/port_s7g2.c
    ${K}/supervisor.c
    ${K}/pod_image.c
    ${K}/pod_stream.c
    ${K}/os/os_freertos.c
    ${K}/services/kgate/kgate.c
    ${K}/services/graphics/graphics.c
    ${K}/services/graphics/font/inter.c
    ${K}/services/home/home.c
    ${K}/services/media/media.c
    ${K}/services/storage/fat.c
    ${K}/services/storage/files.c
    ${K}/services/manage/manage.c
    ${K}/services/config/config.c
    ${K}/services/sign/sign.c
    ${K}/services/sign/sha256.c
    ${K}/services/sign/pubkey.c
    ${K}/services/splash/splash.c
    ${K}/services/splash/logo.c
    ${T}/littlefs/lfs.c
    ${T}/littlefs/lfs_util.c
    ${T}/micro-ecc/uECC.c
    ${DAVE2D_SOURCES}
    ${T}/FreeRTOS/tasks.c
    ${T}/FreeRTOS/list.c
    ${T}/FreeRTOS/portable/GCC/ARM_CM7/r0p1/port.c
)
set_target_properties(embrinos PROPERTIES SUFFIX ".elf" LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/linker/s7g2_flash.ld)

target_include_directories(embrinos PRIVATE
    src
    ${K}/include
    ${K}
    ${K}/os
    ${K}/services/kgate
    ${K}/services/graphics
    ${K}/services/home
    ${K}/services/storage
    ${K}/services/media
    ${K}/services/manage
    ${K}/services/sign
    ${K}/services/config
    ${K}/services/splash
    ${T}/littlefs
    ${T}/micro-ecc
    ${T}/dave2d/inc
    ${T}/dave2d/src
    ${T}/FreeRTOS/include
    ${T}/FreeRTOS/portable/GCC/ARM_CM7/r0p1
)

# Third-party code is not ours to fix.
set_source_files_properties(${T}/micro-ecc/uECC.c PROPERTIES COMPILE_OPTIONS "-w;-O2")
set_source_files_properties(${DAVE2D_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
target_compile_definitions(embrinos PRIVATE uECC_SUPPORTS_secp160r1=0 uECC_SUPPORTS_secp192r1=0
    uECC_SUPPORTS_secp224r1=0 uECC_SUPPORTS_secp256k1=0 uECC_SUPPORT_COMPRESSED_POINT=0)

set(CPU_FLAGS -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard)
target_compile_options(embrinos PRIVATE
    ${CPU_FLAGS} -g3 -ffunction-sections -fdata-sections
    $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra>
    $<$<CONFIG:Debug>:-Og>
    $<$<CONFIG:Release>:-O2>
)
target_link_options(embrinos PRIVATE
    ${CPU_FLAGS} -T${CMAKE_CURRENT_SOURCE_DIR}/linker/s7g2_flash.ld --specs=nano.specs --specs=nosys.specs
    -Wl,--gc-sections -Wl,-Map=embrinos.map -Wl,--print-memory-usage -Wl,--no-warn-rwx-segments
)
add_custom_command(TARGET embrinos POST_BUILD
    COMMAND arm-none-eabi-objcopy -O binary $<TARGET_FILE:embrinos> embrinos.bin
    COMMAND arm-none-eabi-size $<TARGET_FILE:embrinos>)
