/* PE-HMI1 start-up: clock, log, SDRAM, sandbox, display and touch, then the kernel. */
#include "board.h"
#include "embrin/kernel.h"
#include "port_s7g2.h"

int main(void)
{
    irq_enable();
    bool pll_ok = board_clock_init();
    board_cycles_init();
    board_uart_init();
    board_pins_begin();
    board_pin_output(PIN_LED_GREEN, false);
    board_pin_output(PIN_LED_RED, false);
    board_pins_end();

    board_log(" ");
    board_log("EmbrinOS - PE-HMI1 (S7G2) - built %s %s", __DATE__, __TIME__);
    board_log("CPU %lu MHz%s", (unsigned long)(SystemCoreClock / 1000000UL),
              pll_ok ? "" : " (WARNING: PLL setup failed)");

    if (!port_sdram_init()) {
        board_log("SDRAM failed");
        board_panic();
    }
    board_log("SDRAM ok (32 MB)");
    port_sandbox_init();
    if (!port_display_init()) {
        board_log("Display failed");
        board_panic();
    }
    board_log("Display started (800 x 480)");
    if (!port_touch_init()) {
        board_log("WARNING: touch controller not found");
    }
    port_store_init();
    port_console_init();
    kernel_start();
}
