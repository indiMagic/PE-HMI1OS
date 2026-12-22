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

Written from the S7G2 manual Rev 1.50. **First run done on the board** (log read from the RAM ring
`ring` through J-Link, address in the .map; no serial adapter needed): clock 240 MHz, SDRAM, display,
touch (a touch was reported), eMMC (1 GB used of the 2 GB part, byte addressing, 4-bit), the kernel and
Home start, and the file area is made. Found on the way:
- The vector table cannot be read as data at address 0 (it reads 0): the FreeRTOS CM7 port line that
  reloads MSP from VTOR was changed to use `_estack` (marked in `third_party/FreeRTOS/.../port.c`).
- The screen stayed black: graphics plane 2 (unused) resets to DISPSEL = 0, which paints its own
  background colour (black) over everything. GR2_AB1 must be 1 (pass the layer below through).
- The PLL multiplier field is 0x13 for x10.0 and +1 per half step (x20 = 0x27); the "CPU 240 MHz" log
  line is a constant, so a wrong value does not show there.
- A 2 GB eMMC reports SEC_COUNT 0 and uses byte addressing; R1b busy ends are seen on SDD0MON, not ACEND.
The screen shows the picture. Not yet checked by eye: the picture position, colours and touch axes.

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
| eMMC on SDHI1 (4-bit, polled, CMD0/1/2/3/7/6/8/12/13/17/18/24/25) | written, not run | `src/emmc.c` |
| Pod store, `embrin.cfg` copies and file area on the eMMC | written, not run | `src/store.c` |
| Ethernet (KSZ8091, ETHERC1), USB, audio (DAC + WM9001), RNG, sensors | not written | functions answer "not available" |

### Vendor code

With the user's approval (the project rule asks for it), the TES D/AVE 2D driver from Renesas FSP is
in `third_party/dave2d` (Renesas Open License v1.0, use with Renesas devices only). Its d1 layer for
this board is `src/dave_port.c`; `src/gfx2d.c` offers it to the kernel as `port_gfx_fill` /
`port_gfx_copy` (driver interface 0.12). **Not working yet**: the engine stops with a framebuffer
bus error on the first drawing, then switches itself off and the kernel draws in software. Known:
it cannot read the high-speed SRAM (display lists are in SRAM0, `.gpx_ram`); a J-Link reset does
not reset it (`recover()` stops it as in manual 56.10).

### How Pods are stored and run

The eMMC cannot be read through a pointer, so `store.c` keeps the 30 Pod places (64 KB each) and the two
`embrin.cfg` copies as a mirror in SDRAM (0x90400000, 2 MB), loaded at start and written through to the
eMMC on every change (with read-back). The card is used from 16 MB on; a card without the "EMBRSTOR"
signature sector is formatted (places blank) on first use. A Pod is copied from the mirror into the
16 MB slot when it starts. This needed two functions appended to the driver interface (0.12):
`port_pod_link` (the address a Pod is linked for: always the slot here) and `port_pod_exec` (copies
the Pod there). Both have weak defaults in `supervisor.c`, so the STM32 port is unchanged. Install and
move code in `manage.c` uses `port_pod_link`.

Limits: 30 places of 64 KB (1.9 MB of Pods); a Pod larger than that, like Radio, is still the open
decision above. The JPEG block area was given up for the mirror (the JPEG decoder is not written).

Missing steps, in order:
1. Run it: `flash.ps1 -Build` (backup first, `-Yes` to write) and read the log (`monitor.ps1 -Port COMx`
   on the RS-232 connector, or the ring buffer `board_log_ring` in a debugger).
2. Check the eMMC on the first log: "Store: eMMC ... MB" (clock divider, CMD6 bus width, sector mode).
3. Pods keep large read-only data on the eMMC and read it with a storage call (not designed yet).
4. Interrupts: peripheral interrupts need an ICU event link (manual chapter 14); everything so far polls.
5. Ethernet, USB, audio, config and file area.

## Fixed numbers worth double-checking on the first run

- GLCDC `BG_SYNC`, `BG_HSIZE.HP`, `BG_VSIZE.VP` are set to sync + back porch; if the picture is
  shifted, adjust there (`display.c`).
- LED polarity and the panel/backlight enable levels (PA_3, PA_5) are assumed active high.
- Touch coordinates are used as read (x 0..799, y 0..479); swap or mirror in `port_touch_state` if needed.
- SDRAM mode register `0x0030` (CAS latency 3, burst length 1) and timing in `sdram.c`.
