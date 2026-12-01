/*
 * Sonde de temps du cœur NDS, côté ARM7 : à chaque commande de l'ARM9
 * (timing.h), répond TIMING_READY, puis renvoie TIMING_SAMPLES échos par
 * IPCSYNC, par un mot de RAM principale ou par la FIFO de l'IPC. L'ARM7 n'a
 * pas de cache : il lit la RAM principale directement.
 */
#include "ds.h"
#include "timing.h"

#define PING REG32(TIMING_PING)
#define PONG REG32(TIMING_PONG)

static uint32_t receive(void) {
    while ((IPCFIFOCNT & FIFO_RECV_EMPTY) != 0) {
    }
    return IPCFIFORECV;
}

static void echo_sync(void) {
    for (unsigned sample = 0; sample < TIMING_SAMPLES; ++sample) {
        const uint32_t value = (sample & 7u) + 1u;
        while ((IPCSYNC & 15u) != value) {
        }
        IPCSYNC = value << 8u;
    }
}

static void echo_ram(void) {
    for (unsigned sample = 0; sample < TIMING_SAMPLES; ++sample) {
        while (PING != sample + 1u) {
        }
        PONG = sample + 1u;
    }
}

static void echo_fifo(void) {
    for (unsigned sample = 0; sample < TIMING_SAMPLES; ++sample) IPCFIFOSEND = receive();
}

int main(void) {
    IPCFIFOCNT = FIFO_ENABLE | FIFO_SEND_CLEAR;
    for (;;) {
        const uint32_t message = receive();
        if (message == TIMING_COMMAND_RAM) PONG = 0;
        IPCFIFOSEND = TIMING_READY;
        if (message == TIMING_COMMAND_SYNC) echo_sync();
        else if (message == TIMING_COMMAND_RAM) echo_ram();
        else if (message == TIMING_COMMAND_FIFO) echo_fifo();
    }
}
