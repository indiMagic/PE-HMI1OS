/* PE-HMI1 board support: clocks, pins, LEDs, the RS-232 log and a cycle-counter delay. */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "s7g2.h"

#define CPU_HZ 240000000UL
#define PCLKB_HZ 60000000UL

extern uint32_t SystemCoreClock;

/* Pins of the board (docs/PE-HMI1_notes.md) */
#define PIN_LED_GREEN PIN(10, 6)
#define PIN_LED_RED PIN(10, 7)
#define PIN_RS232_ON PIN(5, 8)
#define PIN_LCD_PANEL_ON PIN(10, 3)
#define PIN_LCD_BACKLIGHT PIN(10, 5)
#define PIN_TOUCH_RESET PIN(10, 2)
#define PIN_TOUCH_SCL PIN(2, 5)
#define PIN_TOUCH_SDA PIN(2, 6)

bool board_clock_init(void);              /* 240 MHz from the 24 MHz oscillator; false keeps the reset clock */
void board_sdclk_enable(void);            /* SDCLK output on */
void board_pins_begin(void);              /* unlocks the pin function registers */
void board_pins_end(void);                /* locks them again */
void board_pin_function(uint32_t pin, uint32_t psel, uint32_t flags); /* hands a pin to a peripheral */
void board_pin_output(uint32_t pin, bool level);
void board_pin_input(uint32_t pin, bool pull_up);
bool board_pin_read(uint32_t pin);
void board_led(bool green, bool on);
void board_uart_init(void);               /* SCI1 on the RS-232 connector, 115200 8N1 */
void board_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
const char *board_log_ring(uint32_t *length); /* what was logged, for a debugger without a serial cable */
_Noreturn void board_panic(void);         /* red LED on, stays debuggable */
void board_cycles_init(void);
void board_delay_us(uint32_t us);
void board_delay_ms(uint32_t ms);
uint32_t board_ms(void);                  /* milliseconds since start */

#endif
