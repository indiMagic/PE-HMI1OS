/* The part of the CMSIS-Driver SPI interface that the QCA400x driver uses
 * (third_party/qca400x/atheros_wifi/custom_src/hw_interface/cust_spi_hcd.c). Values follow the
 * CMSIS-Driver specification. The board's implementation is spi_rspi.c (Driver_SPI0). */
#ifndef DRIVER_SPI_H_
#define DRIVER_SPI_H_

#include <stdint.h>

#define ARM_DRIVER_OK 0
#define ARM_DRIVER_ERROR -1
#define ARM_DRIVER_ERROR_BUSY -2
#define ARM_DRIVER_ERROR_TIMEOUT -3
#define ARM_DRIVER_ERROR_UNSUPPORTED -4
#define ARM_DRIVER_ERROR_PARAMETER -5

typedef enum { ARM_POWER_OFF, ARM_POWER_LOW, ARM_POWER_FULL } ARM_POWER_STATE;

#define ARM_SPI_CONTROL_Pos 0
#define ARM_SPI_CONTROL_Msk (0xFFUL << ARM_SPI_CONTROL_Pos)
#define ARM_SPI_MODE_INACTIVE (0x00UL << ARM_SPI_CONTROL_Pos)
#define ARM_SPI_MODE_MASTER (0x01UL << ARM_SPI_CONTROL_Pos)
#define ARM_SPI_SET_BUS_SPEED (0x10UL << ARM_SPI_CONTROL_Pos)

#define ARM_SPI_FRAME_FORMAT_Pos 8
#define ARM_SPI_FRAME_FORMAT_Msk (7UL << ARM_SPI_FRAME_FORMAT_Pos)
#define ARM_SPI_CPOL0_CPHA0 (0UL << ARM_SPI_FRAME_FORMAT_Pos)
#define ARM_SPI_CPOL0_CPHA1 (1UL << ARM_SPI_FRAME_FORMAT_Pos)
#define ARM_SPI_CPOL1_CPHA0 (2UL << ARM_SPI_FRAME_FORMAT_Pos)
#define ARM_SPI_CPOL1_CPHA1 (3UL << ARM_SPI_FRAME_FORMAT_Pos)

#define ARM_SPI_DATA_BITS_Pos 12
#define ARM_SPI_DATA_BITS_Msk (0x3FUL << ARM_SPI_DATA_BITS_Pos)
#define ARM_SPI_DATA_BITS(n) (((n) & 0x3FUL) << ARM_SPI_DATA_BITS_Pos)

#define ARM_SPI_BIT_ORDER_Pos 18
#define ARM_SPI_MSB_LSB (0UL << ARM_SPI_BIT_ORDER_Pos)
#define ARM_SPI_LSB_MSB (1UL << ARM_SPI_BIT_ORDER_Pos)

#define ARM_SPI_SS_MASTER_MODE_Pos 19
#define ARM_SPI_SS_MASTER_UNUSED (0UL << ARM_SPI_SS_MASTER_MODE_Pos)
#define ARM_SPI_SS_MASTER_SW (1UL << ARM_SPI_SS_MASTER_MODE_Pos)
#define ARM_SPI_SS_MASTER_HW_OUTPUT (2UL << ARM_SPI_SS_MASTER_MODE_Pos)

#define ARM_SPI_EVENT_TRANSFER_COMPLETE (1UL << 0)
#define ARM_SPI_EVENT_DATA_LOST (1UL << 1)
#define ARM_SPI_EVENT_MODE_FAULT (1UL << 2)

typedef void (*ARM_SPI_SignalEvent_t)(uint32_t event);

typedef struct {
    int32_t (*Initialize)(ARM_SPI_SignalEvent_t cb_event);
    int32_t (*Uninitialize)(void);
    int32_t (*PowerControl)(ARM_POWER_STATE state);
    int32_t (*Send)(const void *data, uint32_t num);
    int32_t (*Receive)(void *data, uint32_t num);
    int32_t (*Transfer)(const void *data_out, void *data_in, uint32_t num);
    uint32_t (*GetDataCount)(void);
    int32_t (*Control)(uint32_t control, uint32_t arg);
} ARM_DRIVER_SPI;

extern ARM_DRIVER_SPI Driver_SPI0;

#endif
