/* S7G2 registers used by the port. Addresses and bit positions are from
 * "S7G2 Microcontroller Group User's Manual: Hardware" Rev 1.50 (R01UM0001EU0150); the chapter is
 * named at each group. Only registers a driver here uses are listed. */
#ifndef S7G2_H
#define S7G2_H

#include <stdbool.h>
#include <stdint.h>

#include "cm4.h"

/* Chapter 9, Clock Generation Circuit, and chapter 11, Low Power Modes */
#define SYS_SBYCR REG16(0x4001E00C)
#define SYS_MSTPCRA REG32(0x4001E01C)
#define SYS_SCKDIVCR REG32(0x4001E020)
#define SYS_SCKSCR REG8(0x4001E026)
#define SYS_PLLCCR REG16(0x4001E028)
#define SYS_PLLCR REG8(0x4001E02A)
#define SYS_MOSCCR REG8(0x4001E032)
#define SYS_OSCSF REG8(0x4001E03C)
#define SYS_SDCKOCR REG8(0x4001E053)
#define SYS_OPCCR REG8(0x4001E0A0)
#define SYS_MOSCWTCR REG8(0x4001E0A2)
#define SYS_PRCR REG16(0x4001E3FE)
#define SYS_MOMCR REG8(0x4001E413)
#define OSCSF_MOSCSF 0x08U
#define OSCSF_PLLSF 0x20U
#define PRCR_KEY 0xA500U
#define MSTPCRB REG32(0x40047000)
#define MSTPCRC REG32(0x40047004)
#define MSTPCRD REG32(0x40047008)
/* Module-stop bits (0 = running): chapter 11.2 */
#define MSTPB_SCI1 (1UL << 30)
#define MSTPB_IIC1 (1UL << 8)
#define MSTPB_ETHERC1 (1UL << 14)
#define MSTPB_USBFS (1UL << 11)
#define MSTPB_USBHS (1UL << 12)
#define MSTPC_GLCDC (1UL << 4)
#define MSTPC_JPEG (1UL << 5)
#define MSTPC_SDHI1 (1UL << 11)
#define MSTPD_DAC12 (1UL << 20)

/* Chapter 55, Flash Memory: flash cache and wait states */
#define FCACHE_FCACHEE REG16(0x4001C100)
#define FCACHE_FCACHEIV REG16(0x4001C104)
#define FCACHE_FLWT REG8(0x4001C11C)

/* Chapter 20, I/O Ports. Port m registers are 0x20 apart; m = 0..9, 10 = A, 11 = B. */
#define PORT_BASE(m) (0x40040000UL + 0x20UL * (m))
#define PORT_PODR(m) REG16(PORT_BASE(m) + 0x00)
#define PORT_PDR(m) REG16(PORT_BASE(m) + 0x02)
#define PORT_PIDR(m) REG16(PORT_BASE(m) + 0x06)
#define PFS(m, n) REG32(0x40040800UL + 0x40UL * (m) + 4UL * (n))
#define PWPR REG8(0x40040D03)
#define PFS_PODR 0x00000001UL
#define PFS_PDR 0x00000004UL
#define PFS_PCR 0x00000010UL
#define PFS_NCODR 0x00000040UL
#define PFS_DSCR_HIGH 0x00000C00UL
#define PFS_DSCR_MID 0x00000400UL
#define PFS_ASEL 0x00008000UL
#define PFS_PMR 0x00010000UL
#define PFS_PSEL(v) ((uint32_t)(v) << 24)
/* PSEL values, section 20.6 */
#define PSEL_SCI_ODD 0x05U
#define PSEL_IIC 0x07U
#define PSEL_BUS 0x0BU
#define PSEL_USBFS 0x13U
#define PSEL_USBHS 0x14U
#define PSEL_SDHI 0x15U
#define PSEL_ETHER_RMII 0x17U
#define PSEL_GLCDC 0x19U
/* A pin, named like the board: P3_11 is PORT(3, 11) and PA_6 is PORT(10, 6) */
#define PIN(m, n) (((m) << 4) | (n))
#define PIN_PORT(p) ((p) >> 4)
#define PIN_NUM(p) ((p) & 15U)

/* Chapter 15, Buses: SDRAM controller */
#define BSC_SDCCR REG8(0x40003C00)
#define BSC_SDCMOD REG8(0x40003C01)
#define BSC_SDAMOD REG8(0x40003C02)
#define BSC_SDSELF REG8(0x40003C10)
#define BSC_SDRFCR REG16(0x40003C14)
#define BSC_SDRFEN REG8(0x40003C16)
#define BSC_SDICR REG8(0x40003C20)
#define BSC_SDIR REG16(0x40003C24)
#define BSC_SDADR REG8(0x40003C40)
#define BSC_SDTR REG32(0x40003C44)
#define BSC_SDMOD REG16(0x40003C48)
#define BSC_SDSR REG8(0x40003C50)

/* Chapter 25, Serial Communications Interface (SCI1 at 0x40070020) */
#define SCI1_BASE 0x40070020UL
#define SCI1_SMR REG8(SCI1_BASE + 0x00)
#define SCI1_BRR REG8(SCI1_BASE + 0x01)
#define SCI1_SCR REG8(SCI1_BASE + 0x02)
#define SCI1_TDR REG8(SCI1_BASE + 0x03)
#define SCI1_SSR REG8(SCI1_BASE + 0x04)
#define SCI1_RDR REG8(SCI1_BASE + 0x05)
#define SCI1_SEMR REG8(SCI1_BASE + 0x07)

/* Chapter 58, Graphics LCD Controller */
#define GLCDC_BASE 0x400E1000UL
#define GLC(off) REG32(GLCDC_BASE + (off))
#define GLCDC_BG_EN GLC(0x000)
#define GLCDC_BG_PERI GLC(0x004)
#define GLCDC_BG_SYNC GLC(0x008)
#define GLCDC_BG_VSIZE GLC(0x00C)
#define GLCDC_BG_HSIZE GLC(0x010)
#define GLCDC_BG_BGC GLC(0x014)
#define GLCDC_GR1_VEN GLC(0x100)
#define GLCDC_GR1_FLMRD GLC(0x104)
#define GLCDC_GR1_FLM1 GLC(0x108)
#define GLCDC_GR1_FLM2 GLC(0x10C)
#define GLCDC_GR1_FLM3 GLC(0x110)
#define GLCDC_GR1_FLM5 GLC(0x118)
#define GLCDC_GR1_FLM6 GLC(0x11C)
#define GLCDC_GR1_AB1 GLC(0x120)
#define GLCDC_GR1_AB2 GLC(0x124)
#define GLCDC_GR1_AB3 GLC(0x128)
#define GLCDC_GR1_BASE GLC(0x14C)
#define GLCDC_GR2_VEN GLC(0x200)
#define GLCDC_GR2_AB1 GLC(0x220)
#define GLCDC_OUT_VLATCH GLC(0x3C0)
#define GLCDC_OUT_SET GLC(0x3C4)
#define GLCDC_OUT_BRIGHT1 GLC(0x3C8)
#define GLCDC_OUT_BRIGHT2 GLC(0x3CC)
#define GLCDC_OUT_CONTRAST GLC(0x3D0)
#define GLCDC_OUT_CLKPHASE GLC(0x3E4)
#define GLCDC_TCON_TIM GLC(0x404)
#define GLCDC_TCON_STVA1 GLC(0x408)
#define GLCDC_TCON_STVA2 GLC(0x40C)
#define GLCDC_TCON_STVB1 GLC(0x410)
#define GLCDC_TCON_STVB2 GLC(0x414)
#define GLCDC_TCON_STHA1 GLC(0x418)
#define GLCDC_TCON_STHA2 GLC(0x41C)
#define GLCDC_TCON_STHB1 GLC(0x420)
#define GLCDC_TCON_STHB2 GLC(0x424)
#define GLCDC_TCON_DE GLC(0x428)
#define GLCDC_PANEL_CLK GLC(0x450)

/* Chapter 43, SD/MMC Host Interface (SDHI1 at 0x40062400) */
#define SDHI1_BASE 0x40062400UL
#define SDH(off) REG32(SDHI1_BASE + (off))
#define SDH16(off) REG16(SDHI1_BASE + (off))
#define SDHI_CMD SDH(0x00)
#define SDHI_ARG SDH(0x08)
#define SDHI_STOP SDH(0x10)
#define SDHI_SECCNT SDH(0x14)
#define SDHI_RSP10 SDH(0x18)
#define SDHI_INFO1 SDH(0x38)
#define SDHI_INFO2 SDH(0x3C)
#define SDHI_INFO1_MASK SDH(0x40)
#define SDHI_INFO2_MASK SDH(0x44)
#define SDHI_CLK_CTRL SDH(0x48)
#define SDHI_SIZE SDH(0x4C)
#define SDHI_OPTION SDH(0x50)
#define SDHI_BUF0 SDH(0x60)
#define SDHI_DMAEN SDH(0x1B0)
#define SDHI_SOFT_RST SDH(0x1C0)

#endif
