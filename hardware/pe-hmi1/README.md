# hardware/pe-hmi1: the port for the Renesas Synergy PE-HMI1 v2.0 (S7G2)

Empty on purpose: the port is written step by step, on the `pe-hmi1` branch. The facts of the board
(parts, pin map) are in `../../docs/PE-HMI1_notes.md`. To do, in this order:

1. `pod_memory.cmake` (where Pods live, size of a place, CPU flags) and the linker files.
2. Boot, clocks (24 MHz crystal), SDRAM (MT48LC16M16A2 on the SDRAM bus), serial log.
3. Screen (GLCDC, 800x480, frame in SDRAM) and touch (FT5302 on I2C1).
4. eMMC storage (SDHI) and the Pod store: a Pod is copied to SDRAM when it starts (`BOARD_POD_XIP 0`).
5. Ethernet (ETHERC + KSZ8091), USB, audio (DAC), the pin map and the `embrin.cfg` drivers.

The STM32 port (`../stm32h747-disco/src`) is the pattern: every `port_*` function in
`kernel/include/embrin/port.h` has to be provided here. The kernel stays the same for both boards.

## Decisions so far

- **Pod slot:** every Pod is linked for one 16 MB SDRAM slot (`pod_memory.cmake`, `EMBRIN_POD_FIXED_SLOT`).
  `PLACE` in a Pod's CMake file is ignored on this board.
- **Open:** a Pod such as Radio is 47 MB, of which 35 MB are tiles that must stay on the eMMC. The `.kpod`
  format needs a part that is copied to the slot and a part that is only read on demand (a new
  KGate read call, added at the end of the interface). Decide this before porting Radio.
- **Open:** the Cortex-M4 MPU has 8 regions, so the Pod fence (slot, Pod RAM, frame, big memory, flash
  window) has to be designed to fit. The big memory is 10 MB, which is not a power of two.
