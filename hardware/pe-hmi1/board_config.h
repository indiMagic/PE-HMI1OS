/* What the Renesas Synergy PE-HMI1 v2.0 (S7G2) can do. Shared code tests these, not the board name. */
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#define BOARD_PE_HMI1 1
#define BOARD_POD_XIP 0         /* Pods are copied from the eMMC to SDRAM and run there */
#define BOARD_FPU_DOUBLE 0      /* Cortex-M4F: single-precision floating point only */
#define BOARD_SCREEN_W 800
#define BOARD_SCREEN_H 480
#define BOARD_SDRAM_MB 32
#define BOARD_MPU_REGIONS 8

#endif
