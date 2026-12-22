# FreeRTOS

Unmodified FreeRTOS kernel V10.3.1 (MIT), copied from STM32CubeH7 1.11.2. Only the files in use.

queue.c and event_groups.c (for the Wi-Fi driver's semaphores and event flags) are from the same
release, tag V10.3.1-kernel-only of github.com/FreeRTOS/FreeRTOS-Kernel (its tasks.c is identical
to the one here).
