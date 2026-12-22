/* PE-HMI1 implementation of the driver interface and the CPU hooks: Pod sandbox (Cortex-M4
 * MPU, 8 regions), system calls (SVC) and Pod faults. Parts that need a driver which is not
 * written yet answer "not available", so the kernel runs without them. */
#include <stddef.h>
#include <string.h>

#include "board.h"
#include "embrin/kernel.h"
#include "embrin/kgate.h"
#include "embrin/pod.h"
#include "embrin/port.h"
#include "memmap.h"
#include "port_s7g2.h"
#include "usbh.h"
#include "wifi/wifi.h"

/* An NVIC slot no peripheral is linked to (ICU event link not set): raised in software to hand a
 * Pod event to the kernel. */
#define POD_EVENT_IRQn 95U
#define POD_EVENT_PRIORITY 5U

static const void *pod_tcb;
static uint32_t code_addr, code_size, ram_size; /* what the running Pod may touch */
volatile uint32_t port_pod_running;

static struct {
    const char *fault; /* NULL for a system call */
    uint32_t number, a0, a1, *result;
    uint32_t address, pc;
} pending;

void port_log(const char *line) { board_log("%s", line); }

void port_heartbeat(void)
{
    PORT_PODR(10) ^= (uint16_t)(1U << 6);
}

void port_pod_memory(uint8_t **base, uint32_t *size)
{
    *base = (uint8_t *)POD_RAM_ADDR;
    *size = POD_RAM_SIZE;
}

void port_pod_frame(uint8_t **base, uint32_t *size)
{
    *base = (uint8_t *)POD_FRAME_ADDR;
    *size = POD_FRAME_SIZE;
}

void port_pod_big(uint8_t **base, uint32_t *size)
{
    *base = (uint8_t *)POD_BIG_ADDR;
    *size = POD_BIG_SIZE;
}

/* With no Pod running the Pod slot is free, so it holds a .kpod file while it is checked. */
void port_staging(uint8_t **base, uint32_t *size)
{
    *base = (uint8_t *)POD_SLOT_ADDR;
    *size = POD_SLOT_SIZE;
}

uint16_t port_pod_arch(void) { return KPOD_ARCH_ARMV7EM; }
void port_pod_task(const void *task) { pod_tcb = task; }

void port_on_task_switch(const void *task)
{
    port_pod_running = (pod_tcb != NULL && task == pod_tcb);
    control_set(port_pod_running ? (control_get() | 1U) : (control_get() & ~1U));
    isb();
}

void port_restart(void)
{
    dsb();
    SCB_AIRCR = 0x05FA0004UL; /* VECTKEY + SYSRESETREQ */
    for (;;) {
    }
}

/* ---- Pod storage, embrin.cfg and the file area are in store.c ---- */

/* ---- Install source: the "J-Link drive" ----
 * Until the USB host driver exists, a FAT disk image can be written over SWD into the large Pod
 * memory (SDRAM, free while no Pod runs) and installed from in the Menu like a memory stick. The
 * image is recognised by the OEM name "EMBRJLNK" in its boot sector. A Pod that uses the large
 * memory erases it. */
#define JLINK_DRIVE_ADDR POD_BIG_ADDR
#define JLINK_DRIVE_SECTORS (POD_BIG_SIZE / 512U)

static bool jlink_drive_present(void)
{
    const uint8_t *s = (const uint8_t *)JLINK_DRIVE_ADDR;
    return s[510] == 0x55 && s[511] == 0xAA && memcmp(s + 3, "EMBRJLNK", 8) == 0;
}

/* Sources: 0 is the USB drive (usbh.c), 1 the J-Link drive. */
#define MEDIA_USB 0U
#define MEDIA_JLINK 1U

uint32_t port_media_count(void) { return 2; }
const char *port_media_name(uint32_t media) { return media == MEDIA_USB ? "USB drive" : "J-Link drive"; }
const char *port_media_open(uint32_t media)
{
    if (media == MEDIA_USB) {
        return usbh_open(3000);
    }
    return jlink_drive_present() ? NULL : "Nothing loaded: write a disk image over J-Link first";
}
bool port_media_read_many(uint32_t media, uint32_t sector, uint8_t *buffer, uint32_t count)
{
    if (media == MEDIA_USB) {
        return usbh_read(sector, buffer, count);
    }
    if (sector >= JLINK_DRIVE_SECTORS || count > JLINK_DRIVE_SECTORS - sector) {
        return false;
    }
    memcpy(buffer, (const uint8_t *)JLINK_DRIVE_ADDR + sector * 512U, count * 512U);
    return true;
}
bool port_media_read(uint32_t media, uint32_t sector, uint8_t *buffer)
{
    return port_media_read_many(media, sector, buffer, 1);
}
void port_media_close(uint32_t media) { (void)media; }
/* ---- Network: Wi-Fi (GT202 module, wifi/wifi.c). The Ethernet port is not driven yet. ---- */
void port_net_configure(bool dhcp, uint32_t ip, uint32_t mask, uint32_t gateway, uint32_t dns)
{
    wifi_configure_address(dhcp, ip, mask, gateway, dns);
}
void port_wifi_configure(const char *ssid, const char *password) { wifi_configure(ssid, password); }

/* ---- Drivers that are not written yet ---- */

const port_driver_t *port_driver(uint32_t index) { (void)index; return NULL; }
bool port_driver_start(uint32_t index, uint32_t speed, bool loopback)
{
    (void)index; (void)speed; (void)loopback;
    return false;
}
int32_t port_io(uint32_t op, uint32_t channel, uint32_t arg, const uint8_t *tx, uint32_t tx_len,
                uint8_t *rx, uint32_t rx_len)
{
    (void)op; (void)channel; (void)arg; (void)tx; (void)tx_len; (void)rx; (void)rx_len;
    return -1;
}
void port_io_stop(void) {}
bool port_sensor_read(uint32_t id, void *out) { (void)id; (void)out; return false; }
void port_sensors_stop(void) {}
/* embrin.cfg written over SWD (write-config.ps1): the script leaves the record and the copy to replace
 * at the end of the large Pod memory; Home calls port_usb_attached often, with no Pod or Menu
 * running, so the eMMC is free then. The record goes through the same two-copy write as Settings. */
#define CFG_MAILBOX_ADDR (POD_BIG_ADDR + POD_BIG_SIZE - 0x10000U)
#define CFG_MAILBOX_MAGIC 0x4C474643U /* "CFGL" */

static void config_mailbox_poll(void)
{
    volatile uint32_t *box = (volatile uint32_t *)CFG_MAILBOX_ADDR;
    if (box[0] != CFG_MAILBOX_MAGIC) {
        return;
    }
    const uint32_t copy = box[1], size = box[2];
    box[0] = 0;
    const bool ok = copy <= 1U && size > 0 && size <= 0x8000U &&
                    port_config_write(copy, (const void *)(CFG_MAILBOX_ADDR + 16U), size);
    board_log("embrin.cfg from J-Link: copy %lu, %lu bytes, %s", (unsigned long)copy + 1U,
              (unsigned long)size, ok ? "written; it takes effect at the next restart" : "NOT written");
}

/* Home calls this often with watch true: the USB port stays powered and follows plug and unplug.
 * With watch false the port keeps its state for the Menu; it is not polled. */
bool port_usb_attached(bool watch)
{
    if (!watch) {
        return false;
    }
    config_mailbox_poll();
    return usbh_poll();
}
bool port_net_enabled(void) { return wifi_enabled(); }
bool port_net_wireless(void) { return true; }
bool port_wifi_scan(void) { return wifi_scan_start(); }
int32_t port_wifi_results(port_wifi_network_t *out, uint32_t max) { return wifi_results(out, max); }
bool port_wifi_join(const char *ssid, const char *password) { return wifi_join(ssid, password); }
uint32_t port_wifi_state(char *ssid, uint32_t *signal) { return wifi_state(ssid, signal); }
bool port_net_status(port_net_t *out) { return wifi_status(out); }
/* Called when a Pod ends: its sockets are closed; the module keeps its link to the network. */
void port_net_stop(void) { wifi_close_all(); }
int32_t port_sock(uint32_t op, int32_t handle, void *buf, uint32_t len, uint32_t arg)
{
    return wifi_sock(op, handle, buf, len, arg);
}
uint32_t port_net_time(void) { return wifi_time(); }
bool port_random(void *out, uint32_t length) { (void)out; (void)length; return false; }
int32_t port_picture_decode(const uint8_t *jpeg, uint32_t len, uint32_t x, uint32_t y,
                            uint32_t max_w, uint32_t max_h)
{
    (void)jpeg; (void)len; (void)x; (void)y; (void)max_w; (void)max_h;
    return -1;
}

/* The developer console is the log's receiver: SCI1 RDR, polled. */
/* Developer console input written over SWD: the text goes into dev_console, then its length into
 * dev_console_len (tools: hardware/pe-hmi1/console.ps1). */
volatile char dev_console[256] __attribute__((used));
volatile uint32_t dev_console_len __attribute__((used));
static uint32_t dev_console_pos;

int port_console_getc(void)
{
    if (dev_console_pos < dev_console_len && dev_console_len <= sizeof dev_console) {
        return dev_console[dev_console_pos++];
    }
    if (dev_console_len != 0) {
        dev_console_len = 0;
        dev_console_pos = 0;
    }
    return -1;
}
void port_console_init(void) {}

/* ---- The sandbox: Cortex-M4 MPU, 8 regions. Privileged code uses the default map; the Pod task
 * (unprivileged) sees only what regions give it. Region numbers: 0 code slot, 1 Pod RAM, 2 frame,
 * 3 and 4 the big memory (2 MB + 8 MB, because 10 MB is not one power of two). ---- */

#define RASR_ENABLE 1UL
#define RASR_SHARED (1UL << 18)
#define RASR_CACHEABLE (1UL << 17)
#define RASR_XN (1UL << 28)
#define AP_FULL (3UL << 24)
#define AP_READ_ONLY (6UL << 24) /* read-only for privileged and unprivileged */

static uint32_t size_field(uint32_t bytes)
{
    uint32_t n = 4; /* 32 bytes is the smallest */
    while ((1UL << (n + 1U)) < bytes) {
        n++;
    }
    return n;
}

static void region(uint32_t number, uint32_t base, uint32_t bytes, uint32_t access, bool execute)
{
    MPU_RNR = number;
    MPU_RBAR = base;
    MPU_RASR = RASR_ENABLE | RASR_SHARED | RASR_CACHEABLE | access | (execute ? 0U : RASR_XN) |
               (size_field(bytes) << 1);
}

static void region_off(uint32_t number)
{
    MPU_RNR = number;
    MPU_RASR = 0;
}

void port_sandbox_init(void)
{
    MPU_CTRL = 0;
    for (uint32_t i = 0; i < 8; i++) {
        region_off(i);
    }
    MPU_CTRL = 1U | (1U << 2); /* enable, privileged code keeps the default map */
    dsb();
    isb();
    SCB_SHCSR |= (1UL << 16) | (1UL << 17) | (1UL << 18); /* mem, bus and usage fault handlers */
    nvic_set_priority(POD_EVENT_IRQn, POD_EVENT_PRIORITY);
    nvic_enable(POD_EVENT_IRQn);
}

/* Small Pods run from internal SRAM: the S7G2 has no cache, and code fetched from the 16-bit SDRAM
 * is several times slower. The Pod RAM area is split: the lower half is the Pod's RAM, the upper half
 * (one 128 KB MPU region) holds its code. Larger Pods run from the SDRAM slot. */
#define FAST_CODE_ADDR (POD_RAM_ADDR + POD_RAM_SIZE / 2U)
#define FAST_CODE_SIZE (POD_RAM_SIZE / 2U)

uint32_t port_pod_fast(uint32_t stored_size, uint32_t ram_size, uint8_t **base)
{
    *base = (uint8_t *)FAST_CODE_ADDR;
    return stored_size <= FAST_CODE_SIZE && ram_size <= POD_RAM_SIZE / 2U ? FAST_CODE_SIZE : 0U;
}

/* The Pod sees its code (read, execute), its RAM and its frame. */
uint32_t port_pod_protect(const void *code, uint32_t bytes, uint32_t wanted_ram)
{
    MPU_CTRL = 0;
    dsb();
    if (code == NULL) {
        for (uint32_t i = 0; i < 5; i++) {
            region_off(i);
        }
        code_addr = code_size = ram_size = 0;
    } else if ((uint32_t)code >= 0x00200000UL && (uint32_t)code < 0x00400000UL) {
        /* kept in the upper half of the internal flash (pod_flash.c): that half, read only */
        code_addr = (uint32_t)code;
        code_size = bytes;
        region(0, 0x00200000UL, 0x00200000UL, AP_READ_ONLY, true);
        ram_size = POD_RAM_SIZE;
        (void)wanted_ram;
        region(1, POD_RAM_ADDR, POD_RAM_SIZE, AP_FULL, false);
        region(2, POD_FRAME_ADDR, POD_FRAME_SIZE, AP_FULL, false);
    } else if ((uint32_t)code == FAST_CODE_ADDR) {
        code_addr = (uint32_t)code;
        code_size = bytes;
        region(0, FAST_CODE_ADDR, FAST_CODE_SIZE, AP_READ_ONLY, true);
        region(1, POD_RAM_ADDR, POD_RAM_SIZE / 2U, AP_FULL, false);
        region(2, POD_FRAME_ADDR, POD_FRAME_SIZE, AP_FULL, false);
        ram_size = POD_RAM_SIZE / 2U;
        (void)wanted_ram;
    } else {
        code_addr = (uint32_t)code;
        code_size = bytes;
        region(0, POD_SLOT_ADDR, POD_SLOT_SIZE, AP_READ_ONLY, true);
        ram_size = POD_RAM_SIZE; /* one region: the whole area */
        (void)wanted_ram;
        region(1, POD_RAM_ADDR, POD_RAM_SIZE, AP_FULL, false);
        region(2, POD_FRAME_ADDR, POD_FRAME_SIZE, AP_FULL, false);
    }
    MPU_CTRL = 1U | (1U << 2);
    dsb();
    isb();
    return ram_size;
}

void port_pod_big_open(void)
{
    MPU_CTRL = 0;
    dsb();
    region(3, POD_BIG_ADDR, 0x00200000U, AP_FULL, false);
    region(4, POD_BIG_ADDR + 0x00200000U, 0x00800000U, AP_FULL, false);
    MPU_CTRL = 1U | (1U << 2);
    dsb();
    isb();
}

/* The interrupt is taken as soon as the current handler returns, before the Pod can execute
 * another instruction. */
static void raise_pod_event(void)
{
    nvic_pend(POD_EVENT_IRQn);
    dsb();
    isb();
}

void PodEvent_Handler(void)
{
    if (pending.fault != NULL) {
        kernel_pod_fault_isr(pending.fault, pending.address, pending.pc);
    } else {
        kernel_pod_syscall_isr(pending.number, pending.a0, pending.a1, pending.result);
    }
}

/* A stacked exception frame must lie in the Pod's RAM before the kernel reads it. */
static bool in_pod_ram(uint32_t sp)
{
    return ram_size != 0 && sp >= POD_RAM_ADDR && sp <= POD_RAM_ADDR + ram_size - 32U;
}

__attribute__((used)) static void pod_svc(uint32_t *frame)
{
    uint32_t sp = (uint32_t)frame;

    pending.fault = "bad system call";
    pending.address = sp;
    pending.pc = 0;
    if (in_pod_ram(sp)) {
        pending.pc = frame[6];
        if (pending.pc - 2U - code_addr < code_size &&
            *(const uint8_t *)(pending.pc - 2U) == KG_SVC) {
            pending.fault = NULL;
            pending.a0 = frame[0];
            pending.a1 = frame[1];
            pending.number = frame[4]; /* r12 */
            pending.result = &frame[0];
        }
    }
    raise_pod_event();
}

/* SVC from the running Pod is a system call; otherwise FreeRTOS is starting. */
__attribute__((naked)) void SVC_Handler(void)
{
    __asm volatile(
        "tst lr, #4            \n"
        "beq 1f                \n"
        "ldr r0, =port_pod_running \n"
        "ldr r0, [r0]          \n"
        "cbz r0, 1f            \n"
        "mrs r0, psp           \n"
        "b pod_svc             \n"
        "1: b vPortSVCHandler  \n");
}

__attribute__((used)) static void fault(uint32_t exc_return, uint32_t *psp, const char *kind)
{
    uint32_t status = SCB_CFSR;
    uint32_t address = (status & 0x80U) ? SCB_MMFAR : (status & 0x8000U) ? SCB_BFAR : 0U;
    uint32_t sp = (uint32_t)psp;
    uint32_t pc = in_pod_ram(sp) ? psp[6] : 0U;

    /* Only a fault raised by the Pod itself is survivable. */
    if (!port_pod_running || (exc_return & 8U) == 0) {
        board_log("KERNEL FAULT: %s CFSR=0x%08lX address=0x%08lX", kind, (unsigned long)status,
                  (unsigned long)address);
        board_panic();
    }
    SCB_CFSR = status;
    SCB_HFSR = SCB_HFSR;
    FPU_FPCCR &= ~(1UL << 0); /* LSPACT: drop the Pod's unsaved FPU registers */
    pending.fault = kind;
    pending.address = address;
    pending.pc = pc;
    raise_pod_event();
}

#define FAULT_HANDLER(name, kind)                                                              \
    static const char name##_kind[] __attribute__((used)) = kind;                              \
    __attribute__((naked)) void name(void)                                                     \
    {                                                                                          \
        __asm volatile("mov r0, lr \n mrs r1, psp \n ldr r2, =" #name "_kind \n b fault");     \
    }

FAULT_HANDLER(HardFault_Handler, "hard fault")
FAULT_HANDLER(MemManage_Handler, "memory access violation")
FAULT_HANDLER(BusFault_Handler, "bus fault")
FAULT_HANDLER(UsageFault_Handler, "illegal instruction")

void xPortSysTickHandler(void);
void SysTick_Handler(void)
{
    xPortSysTickHandler();
}
