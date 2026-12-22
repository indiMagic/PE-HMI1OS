# PE-HMI1 OS — instructions for Claude

PE-HMI1 OS is a fork of EmbrinOS (project `../OS`) for the Renesas Synergy PE-HMI1 v2.0. EmbrinOS is a lightweight operating system for microcontrollers. Hardware drivers live in the firmware (internal flash) and are switched on or off at boot by `embrin.cfg` on external flash. Apps ("Pods") are installed on external flash, shown as icons on a home screen, and run one at a time in a sandbox.

The full specification is `docs/KyronOS_SRS.pdf` (KY-SRS-001 v2.0). Requirement IDs such as `CFG-04` refer to it. The system was called KyronOS before; the SRS still uses that name (and `kyron.cfg`). When a task names an ID, read that section first.

Every document and the start-up screen follow `docs/BRANDING.md` (logo, cover page, author and company). Build the PDFs with `python tools/make-docs.py`, the logo files with `python tools/make-logo.py`.

## Architecture rules (never break these)

1. **Three layers: hardware -> kernel -> user programs.**
   - `hardware/<board>/` holds ALL hardware-specific code: drivers, pin map, CPU hooks, linker files, vendor SDK use.
   - `kernel/` is identical for every board. It must not include vendor headers (`stm32h7xx*.h`, `esp_*.h`, `driver/*.h`) or touch registers. It calls only the driver interface in `kernel/include/embrin/`.
   - Pods talk only to the kernel through KGate.
2. **The kernel is built on FreeRTOS** through a thin OS abstraction in `kernel/os/`. On ESP32-S3 this is ESP-IDF's FreeRTOS (Wi-Fi/BLE need it).
3. **The driver interface and the KGate API are versioned and append-only.** Never change or remove an existing function. Add new ones at the end and bump the minor version.
4. **Disabled drivers use zero RAM.** A driver allocates buffers, tasks and DMA only in its start function, never statically.
5. **Pin ownership goes through the pin manager.** No driver configures a pin it was not granted.
6. **Core drivers** (external flash, display, touch) always start before `embrin.cfg` is read and can never be disabled.
7. **Only the Settings Pod writes `embrin.cfg`.** Writes go to the second copy and then switch over (two copies plus checksum).
8. **No fixed addresses in the kernel.** Framebuffers, Pod slots and heaps come from the port's memory map.

## Board

Renesas Synergy PE-HMI1 v2.0: S7G2 (Cortex-M4F 240 MHz, MPU, 4 MB code flash, 640 KB SRAM), 32 MB SDRAM (MT48LC16M16A2), 2 GB eMMC on SDHI (no QSPI flash, **not memory-mapped: Pods are copied to SDRAM and run there**), 7" 800x480 RGB (GLCDC), FT5302 touch on I2C1, KSZ8091 Ethernet (RMII, MDIO readable), USB host and device, DAC speaker, SEGGER J-Link Lite on J12. Facts and pin map: `docs/PE-HMI1_notes.md`. Hardware folder: `hardware/pe-hmi1/` (the port is still to be written, see its README). Build: CMake + arm-none-eabi-gcc, Pods with `-mcpu=cortex-m4 -mfpu=fpv4-sp-d16` (single-precision floats only, no `double`).

## Rules for this project

- Architecture rules above stay. The kernel is a copy of EmbrinOS's; keep it free of vendor headers.
- No Renesas vendor package (SSP) code without asking; registers are programmed directly from the manual.
- Register reference: `S7G2 Microcontroller Group User's Manual, Rev 1.50` (`r01um0001eu0150-synergy-s7g2.pdf`, 2140 pages) and the datasheet `r01ds0262eu0150-synergy-s7g2.pdf`, both in `Downloads/PE-HMI1-v20-Design-Files` (not in the repository). Board manual: `s7g2-hmi-product-example-pe-hmi1-users-manual.pdf` in the same folder. Look up each register in the manual; note the manual section in the driver's comment.
- Do not write the board's internal flash without asking (it holds Renesas's demo; keep a backup first). Boot switch: S3 position 6 off = boot from flash. Debug: J-Link Lite on J12 (SWD P1_8/P3_0), board power off while plugging it.
- Commit messages start with the requirement IDs or `PORT:`.

## Commands

- Build: in `hardware/pe-hmi1`: `cmake --preset release`, then `cmake --build --preset release` (arm-none-eabi-gcc).
  Output: `build/release/embrinos.elf` and `embrinos.bin`.
- Load: `hardware/pe-hmi1/flash.ps1 [-Build] [-Yes]` (SEGGER J-Link; backs up the board first; writes only with `-Yes`).
- Log: RS-232 connector, 115200 8N1: `hardware/pe-hmi1/monitor.ps1 -Port COMx`.

## Current milestone

Boot, clock, SDRAM, display, touch and the kernel are written and build; none of it has run on the
board yet. Next: first run and log, then the eMMC Pod store (see `hardware/pe-hmi1/README.md`).
