# hardware/pe-hmi1: the port for the Renesas Synergy PE-HMI1 v2.0 (S7G2)

Empty on purpose: the port is written step by step. The facts of the board are in
`../../docs/PE-HMI1_notes.md`. Still to do, in this order:

1. `pod_memory.cmake` (where Pods live and how big a place is) and the linker files.
2. Boot, clocks (24 MHz crystal), SDRAM (MT48LC16M16A2 on the SDRAM bus), serial log.
3. Screen (GLCDC, 800x480, frame in SDRAM) and touch (FT5302 on I2C1).
4. eMMC storage (SDHI) and the Pod store: Pods are copied to SDRAM and run there.
5. Ethernet (ETHERC + KSZ8091), USB, audio (DAC), the pin map and `embrin.cfg` drivers.

The STM32 port in the EmbrinOS project (`../OS/hardware/stm32h747-disco/src`) is the pattern: every
`port_*` function in `kernel/include/embrin/port.h` has to be provided here.
