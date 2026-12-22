# Renesas Synergy PE-HMI1 v2.0: what the board has

Read from the board's own design files (schematic `PE-HMI1_v2.0.pdf` and parts list, in
`Downloads/PE-HMI1-v20-Design-Files`) on 2026-12-21. Nothing here is ported yet: this is the
fact sheet for a future `hardware/pe-hmi1/`.

## Parts

| Block | Part | Connection |
|---|---|---|
| MCU | Renesas Synergy S7G2 (FBGA224), Cortex-M4F 240 MHz, up to 4 MB code flash, 64 KB data flash, up to 640 KB SRAM, Arm MPU | |
| SDRAM | Micron MT48LC16M16A2, 32 MB, 16-bit, 133 MHz | MCU SDRAM bus: DQ0-15, A1-A15, RAS# P3_11, CAS# P3_12, WE# P6_10, CKE P6_9, SDCS# P6_11, SDCLK P6_2, DQM0 P6_1, DQM1 P6_8 |
| Storage | Micron eMMC 2 GB (MTFC2GMDEA), 4-bit | SDHI: CLK P5_0, CMD P5_1, D0-D3 P5_2..P5_5, RST# P9_3. **No QSPI flash on this board.** |
| Display | 7" TFT 800x480, 24-bit RGB | GLCDC: D0-D23 (see the LCD sheet), CLK P9_0, DE P3_13, VSYNC P3_14, HSYNC P3_15, panel on PA_3, backlight enable PA_5 |
| Touch | FocalTech FT5302 (capacitive) | I2C1: SCL P2_5, SDA P2_6; reset PA_2; interrupt P0_8 |
| Ethernet | Micrel KSZ8091 RMII PHY (MDIO readable), PoE | ETHERC1: MDC P4_3, MDIO P4_4, TX_EN P4_5, TXD0 P7_0, TXD1 P4_6, RXD0 P7_2, RXD1 P7_3, RX_ER P7_4, CRS_DV P7_5, REF50CK P7_1; reset# P7_6; interrupt P0_2 |
| USB | one host port (J3), one device port (J2), on-chip transceivers | host power enable PB_0, overcurrent P7_7; device VBUS sense P4_7 |
| Audio | Wolfson WM9001 1 W speaker driver, fed by the DAC; MAX9814 microphone amplifier | DAC0 P0_14, speaker enable PA_4, microphone on AN101 P0_5 |
| Serial | ISL41387 RS232/RS485, IFX1050 CAN | SCI1: RXD P7_8, TXD P7_9, CTS P7_11, RTS P7_12, RS-485 direction PB_6, RS_ON P5_8; CAN0: CTX P4_1, CRX P4_2; CAN1: CTX P5_12, CRX P5_11 |
| Wi-Fi | Longsys GT202 module | SPI A: MISOA P4_10, MOSIA P4_11, RSPCKA P4_12, SSLA0 P4_13; interrupt P0_1; power-down# P9_4 |
| Bluetooth | Panasonic PAN1326B | HCI over SCI8: TXD PB_4, RXD PB_5, CTS PB_2, RTS PB_3; shutdown# PB_1 |
| Other | ambient light sensor on AN000 P0_0; LEDs: green PA_6, red PA_7; SWD on P1_8 (SWDIO) and P3_0 (SWCLK), J-Link Lite on J12 | |

## What this means for EmbrinOS

- Same CPU family as the STM32 port (Arm, MPU), so the Pod format and sandbox carry over. The M4F has a
  single-precision FPU and no data cache: Pods must be built with `-mcpu=cortex-m4 -mfpu=fpv4-sp-d16`
  and must not use `double`.
- The eMMC is not memory-mapped: Pods cannot run in place. They have to be copied into SDRAM and run
  there (the MPU must allow execution in the SDRAM region).
- The Radio Pod's 47 MB of map tiles do not fit in 32 MB of SDRAM; its tile reader would need a "read
  from storage" call.
- The KSZ8091 PHY can be read over MDIO, so the link and unplug states are real (no router probe).

## Confirmed from Renesas's Washing_Machine example project for this board

Read as a reference only (its code and the Synergy Software Package are not used).

- **Chip:** R7FS7G27H2A01CBD, BGA 224. Linker script of the example: code flash 4 MB at `0x00000000`,
  SRAM 640 KB at `0x1FFE0000`, data flash 64 KB at `0x40100000`, **SDRAM 32 MB at `0x90000000`**
  (the QSPI window at `0x60000000` is in the generic script but the board has no QSPI chip).
- **Screen timing (800 x 480):** horizontal total 1024, active 800, back porch 46, sync width 20;
  vertical total 525, active 480, back porch 23, sync width 10; all syncs active low, data enable
  active high, sync on rising edge; output 24-bit RGB888, input RGB565 in the example; panel clock
  divider 8 (dot clock about 32 MHz at 60 Hz: 1024 x 525 x 60).
- **Touch:** FT5302 at I2C address `0x38`, channel I2C1, fast mode (400 kHz).
- **Pin file:** `S7G2-PE-HMI.pincfg` in that project lists every pin function of the board.
