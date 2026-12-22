cmake_minimum_required(VERSION 3.22)
project(embrinos_pe_hmi1 C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(K ${CMAKE_CURRENT_SOURCE_DIR}/../../kernel)
set(T ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party)

file(GLOB DAVE2D_SOURCES ${T}/dave2d/src/*.c)

# Qualcomm QCA400x host driver for the GT202 Wi-Fi module (BSD-3, unmodified; see its SOURCE.txt).
set(QCA ${T}/qca400x/atheros_wifi)
set(QCA_SOURCES
    ${QCA}/common_src/api_interface/api_init.c
    ${QCA}/common_src/api_interface/api_ioctl.c
    ${QCA}/common_src/api_interface/api_txrx.c
    ${QCA}/common_src/api_interface/api_wmi_rx.c
    ${QCA}/common_src/bmi/bmi.c
    ${QCA}/common_src/driver/driver_diag.c
    ${QCA}/common_src/driver/driver_init.c
    ${QCA}/common_src/driver/driver_main.c
    ${QCA}/common_src/driver/driver_netbuf.c
    ${QCA}/common_src/driver/driver_txrx.c
    ${QCA}/common_src/hcd/spi_hcd.c
    ${QCA}/common_src/htc/htc.c
    ${QCA}/common_src/hw_interface/hw_api.c
    ${QCA}/common_src/qapi/qcom_api.c
    ${QCA}/common_src/reorder/rcv_aggr.c
    ${QCA}/common_src/stack_common/api_stack_offload.c
    ${QCA}/common_src/storerecall/dset.c
    ${QCA}/common_src/storerecall/dset_api.c
    ${QCA}/common_src/storerecall/storerecall.c
    ${QCA}/common_src/util/util.c
    ${QCA}/common_src/wmi/wmi.c
    ${QCA}/custom_src/api_interface/cust_api_init.c
    ${QCA}/custom_src/api_interface/cust_api_ioctl.c
    ${QCA}/custom_src/api_interface/cust_api_txrx.c
    ${QCA}/custom_src/api_interface/cust_api_wmi_rx.c
    ${QCA}/custom_src/driver/cust_driver_main.c
    ${QCA}/custom_src/driver/cust_driver_netbuf.c
    ${QCA}/custom_src/hw_interface/cust_spi_hcd.c
    ${QCA}/custom_src/osal/osal.c
    ${QCA}/custom_src/qapi/custom_qcom_api.c
    ${QCA}/custom_src/stack_custom/cust_api_stack_offload.c
    ${QCA}/custom_src/stack_custom/cust_api_stack_txrx.c
    ${T}/qca400x/port/dns/qcom_dns.c
)
set(WIFI_SOURCES src/wifi/wifi.c src/wifi/spi_rspi.c src/wifi/cmsis_os2.c src/wifi/tls.c)

# Mbed TLS (Apache-2.0, unmodified) for https: the module's own TLS does not answer. Every library
# file is built; the configuration (src/wifi/tls_config.h) leaves out what is not used.
file(GLOB MBEDTLS_SOURCES ${T}/mbedtls/library/*.c)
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
    src/pod_flash.c
    src/heap.c
    ${WIFI_SOURCES}
    ${QCA_SOURCES}
    ${MBEDTLS_SOURCES}
    ${K}/supervisor.c
    ${K}/pod_image.c
    ${K}/pod_stream.c
    ${K}/os/os_freertos.c
    ${K}/services/kgate/kgate.c
    ${K}/services/graphics/graphics.c
    ${K}/services/graphics/font/inter.c
    ${K}/services/home/home.c
    ${K}/services/home/wifi_icons.c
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
    ${T}/FreeRTOS/queue.c
    ${T}/FreeRTOS/event_groups.c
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
set_source_files_properties(${QCA_SOURCES} PROPERTIES COMPILE_OPTIONS "-w;-Os;-Wno-error=incompatible-pointer-types;-Wno-error=int-conversion;-Wno-error=implicit-function-declaration;-Wno-error=implicit-int")
# The Wi-Fi files see the QCA400x headers; the board's own configuration (src/wifi: a_config.h,
# QCA400x_Config.h, cmsis_os2.h, Driver_SPI.h) comes first.
set(QCA_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/src/wifi ${QCA} ${QCA}/include ${QCA}/include/AR6002 ${QCA}/common_src/include
    ${QCA}/common_src/hcd ${QCA}/common_src/stack_common ${QCA}/common_src/wmi ${QCA}/custom_src/include
    ${QCA}/custom_src/stack_custom ${T}/qca400x/port)
set_source_files_properties(${MBEDTLS_SOURCES} PROPERTIES COMPILE_OPTIONS "-w;-Os")
foreach(f ${MBEDTLS_SOURCES} src/wifi/tls.c)
    set_property(SOURCE ${f} APPEND PROPERTY INCLUDE_DIRECTORIES ${T}/mbedtls/include ${T}/mbedtls/library
        ${CMAKE_CURRENT_SOURCE_DIR}/src/wifi)
    set_property(SOURCE ${f} APPEND PROPERTY COMPILE_DEFINITIONS MBEDTLS_CONFIG_FILE="tls_config.h")
endforeach()
foreach(f ${QCA_SOURCES} ${WIFI_SOURCES})
    set_property(SOURCE ${f} APPEND PROPERTY INCLUDE_DIRECTORIES ${QCA_INCLUDES})
    set_property(SOURCE ${f} APPEND PROPERTY COMPILE_DEFINITIONS RTE_CMSIS_RTOS2)
endforeach()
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
