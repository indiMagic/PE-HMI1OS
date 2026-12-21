/* KGate dispatcher: checks and carries out a Pod's system call. */
#ifndef EMBRIN_KGATE_SERVICE_H
#define EMBRIN_KGATE_SERVICE_H

#include <stdint.h>

typedef struct {
    const char *name;    /* kernel copy of the Pod's name */
    const uint8_t *code; /* the Pod's image in flash */
    uint32_t code_size;
    const uint8_t *ram; /* the Pod's RAM */
    uint32_t ram_size;
    const uint8_t *frame; /* where the Pod draws */
    uint32_t frame_size;
    const uint32_t *touch; /* state returned by KG_CALL_TOUCH */
    uint8_t *big;          /* the large memory, once the Pod has asked for it */
    uint32_t big_size;
    uint32_t *big_open;    /* bytes of it the Pod may use; 0 until asked for */
} kgate_pod_t;

typedef enum {
    KGATE_DONE,  /* resume the Pod with *result */
    KGATE_SLEEP, /* resume it after *sleep_ms */
    KGATE_END,   /* the Pod is finished */
} kgate_action_t;

kgate_action_t kgate_call(const kgate_pod_t *pod, uint32_t number, uint32_t a0, uint32_t a1,
                          uint32_t *result, uint32_t *sleep_ms);

#endif
