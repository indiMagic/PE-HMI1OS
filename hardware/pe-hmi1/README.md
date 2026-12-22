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

## Status (2026-12-21)

Written from the S7G2 manual Rev 1.50. **Nothing has run on the board yet**: the image builds and
links, but no register value has been seen working. Expect to fix bits when the first log arrives.

| Part | State | File |
|---|---|---|
| Start-up, vectors, option memory (OFS0/OFS1 = erased) | written | `src/startup.c`, `linker/s7g2_flash.ld` |
| Clock 24 MHz -> PLL 240 MHz, PCLKB 60, SDCLK 120 | written | `src/board.c` |
| Log on SCI1 (RS-232 connector, 115200) and a RAM ring | written | `src/board.c` |
| SDRAM 32 MB with data/address/end test | written | `src/sdram.c` |
| Display: GLCDC 800 x 480 RGB565, two scan buffers, row copy | written | `src/display.c` |
| Touch: FT5302 by bit-banged I2C | written | `src/display.c` |
| Sandbox: Cortex-M4 MPU, 5 of 8 regions | written | `src/port_s7g2.c` |
| FreeRTOS: the CM7 r0p1 port of V10.3.1 (same ARMv7-M code), 1 kHz tick | in use | `src/FreeRTOSConfig.h` |
| eMMC (SDHI1) and the Pod store on it | **not written** | needs a kernel step, see below |
| Ethernet (KSZ8091, ETHERC1), USB, audio (DAC + WM9001), RNG, sensors | not written | functions answer "not available" |
| Config on the board, file area | not written | `port_config` returns none |

Home starts without Pods until the eMMC store exists. Missing steps, in order:
1. Run it: `flash.ps1 -Build` (backup first, `-Yes` to write) and read the log (`monitor.ps1 -Port COMx`
   on the RS-232 connector, or the ring buffer `board_log_ring` in a debugger).
2. eMMC: SDHI1 in 4-bit mode (pins P5_0..P5_5, reset P9_3), then Pod places on it.
3. The kernel reads a Pod through a pointer (`port_pod_store`). Here the Pod must be copied from
   the eMMC into the SDRAM slot first. Plan: a new function at the end of the driver interface,
   `port_pod_load(index, &image, &size)`, used where the supervisor starts a Pod; the places keep
   being scanned through small reads for the icon. Pods keep large read-only data on the eMMC and read it
   with a storage call.
4. Interrupts: peripheral interrupts need an ICU event link (manual chapter 14); everything so far polls.
5. Ethernet, USB, audio, config and file area.

## Fixed numbers worth double-checking on the first run

- GLCDC `BG_SYNC`, `BG_HSIZE.HP`, `BG_VSIZE.VP` are set to sync + back porch; if the picture is
  shifted, adjust there (`display.c`).
- LED polarity and the panel/backlight enable levels (PA_3, PA_5) are assumed active high.
- Touch coordinates are used as read (x 0..799, y 0..479); swap or mirror in `port_touch_state` if needed.
- SDRAM mode register `0x0030` (CAS latency 3, burst length 1) and timing in `sdram.c`.
