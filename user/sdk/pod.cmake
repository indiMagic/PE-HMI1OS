# Builds a native Pod:
#   embrin_add_pod(<target> NAME <text> PLACE <block> ICON <png> SOURCES <files...>
#                 [STACK <bytes>] [HEAP <bytes>])
# Writes <target>.kpod. PLACE is the 128 KB block the Pod is linked for; the board may install
# it elsewhere. A Pod larger than one block takes the following ones too.
set(EMBRIN_ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(EMBRIN_PORT stm32h747-disco CACHE STRING "Board port the Pod is linked for")
find_package(Python3 REQUIRED COMPONENTS Interpreter)

function(embrin_add_pod target)
    cmake_parse_arguments(POD "" "NAME;PLACE;ICON;STACK;HEAP" "SOURCES" ${ARGN})
    if(NOT POD_STACK)
        set(POD_STACK 16384)
    endif()
    if(NOT POD_HEAP)
        set(POD_HEAP 16384)
    endif()
    include(${EMBRIN_ROOT}/hardware/${EMBRIN_PORT}/pod_memory.cmake)
    if(NOT DEFINED EMBRIN_POD_CPU)  # a port with another core sets this in its pod_memory.cmake
        set(EMBRIN_POD_CPU -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard)
    endif()
    if(EMBRIN_POD_FIXED_SLOT)  # every Pod runs from the one slot (copied to RAM): PLACE does not matter
        set(flash ${EMBRIN_POD_STORE})
        set(room ${EMBRIN_POD_MAX_SIZE})
    else()
        math(EXPR flash "${EMBRIN_POD_STORE} + ${POD_PLACE} * ${EMBRIN_POD_PLACE_SIZE}" OUTPUT_FORMAT HEXADECIMAL)
        math(EXPR room "(${EMBRIN_POD_PLACES} - ${POD_PLACE}) * ${EMBRIN_POD_PLACE_SIZE}")
    endif()
    if(room GREATER EMBRIN_POD_MAX_SIZE)
        set(room ${EMBRIN_POD_MAX_SIZE})
    endif()
    set(memory_ld ${CMAKE_CURRENT_BINARY_DIR}/pod_memory.ld)
    file(WRITE ${memory_ld} "MEMORY
{
    CODE (rx) : ORIGIN = ${flash}, LENGTH = ${room}
    RAM  (rw) : ORIGIN = ${EMBRIN_POD_RAM}, LENGTH = ${EMBRIN_POD_RAM_SIZE}
    FRAME (rw) : ORIGIN = ${EMBRIN_POD_FRAME}, LENGTH = ${EMBRIN_POD_FRAME_SIZE}
}
")
    set(icon_c ${CMAKE_CURRENT_BINARY_DIR}/icon.c)
    add_custom_command(OUTPUT ${icon_c}
        COMMAND ${Python3_EXECUTABLE} ${EMBRIN_ROOT}/tools/icon2c.py
                ${CMAKE_CURRENT_SOURCE_DIR}/${POD_ICON} ${icon_c}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${POD_ICON} ${EMBRIN_ROOT}/tools/icon2c.py
        VERBATIM)

    set(cpu ${EMBRIN_POD_CPU})
    add_executable(${target} ${POD_SOURCES} ${icon_c}
        ${EMBRIN_ROOT}/user/sdk/src/pod_start.c
        ${EMBRIN_ROOT}/user/sdk/src/kgate_arm.c
        ${EMBRIN_ROOT}/user/sdk/gfx/pg.c)
    target_link_libraries(${target} PRIVATE m)  # floorf/ceilf: the M4 FPU has no rounding instructions
    set_target_properties(${target} PROPERTIES SUFFIX ".elf"
        LINK_DEPENDS "${memory_ld};${EMBRIN_ROOT}/user/sdk/pod.ld")
    target_include_directories(${target} PRIVATE ${EMBRIN_ROOT}/kernel/include ${EMBRIN_ROOT}/user/sdk/gfx)
    target_compile_definitions(${target} PRIVATE POD_NAME="${POD_NAME}")
    target_compile_options(${target} PRIVATE ${cpu} -O2 -g3 -fno-math-errno -Wall -Wextra
        -ffunction-sections -fdata-sections -mword-relocations)
    target_link_options(${target} PRIVATE ${cpu} -nostartfiles --specs=nano.specs --specs=nosys.specs -u _printf_float
        -T${memory_ld} -T${EMBRIN_ROOT}/user/sdk/pod.ld
        -Wl,--defsym=__pod_stack_size=${POD_STACK} -Wl,--defsym=__pod_heap_size=${POD_HEAP}
        -Wl,--gc-sections -Wl,--emit-relocs -Wl,--no-warn-rwx-segments -Wl,--print-memory-usage)

    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${target}> ${target}.bin
        COMMAND ${Python3_EXECUTABLE} ${EMBRIN_ROOT}/tools/kpod-pack.py ${target}.bin ${target}.kpod $<TARGET_FILE:${target}>
        COMMAND ${Python3_EXECUTABLE} ${EMBRIN_ROOT}/tools/kpod-sign.py sign ${target}.kpod
        COMMAND ${CMAKE_COMMAND} -E make_directory ${EMBRIN_ROOT}/user/kpod
        COMMAND ${CMAKE_COMMAND} -E copy ${target}.kpod ${EMBRIN_ROOT}/user/kpod/${target}.kpod
        VERBATIM)
endfunction()
