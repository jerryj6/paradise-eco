#ifndef FLASHAPP_BATTERY_H
#define FLASHAPP_BATTERY_H

#include "../eco_battery.h"

/* Mirror Neon stock's Q16.16 update at 0x10004daa. The RAM applet has
 * replaced the game, so its cached getter and IRQ handler are unavailable. */
static inline uint32_t battery_update(uint32_t previous, uint32_t adc) {
    uint32_t sample = (adc * 0xd333u) >> 8;
    int32_t delta = (int32_t)sample - (int32_t)previous;
    return (uint32_t)((int32_t)previous + ((delta * 0xccc) >> 16));
}

/* Use a fresh conversion event. The completion bit may already be high
 * on entry. In that case wait for a new IRQ or a low-to-high transition. */
static inline uint32_t battery_sample(void) {
    REG(0xE000E280u) = 1u << 9;
    uint32_t cmd = REG(0x4003A004u);
    uint32_t was_done = cmd & 2u;
    REG(0x4003A004u) = cmd | 1u;
    for (uint32_t t = 0; t < 100000u; ++t) {
        uint32_t done = REG(0x4003A004u) & 2u;
        if ((done && !was_done) || (REG(0xE000E200u) & (1u << 9)))
            return (REG(0x4003A008u) >> 6) & 0x3ffu;
        was_done = done;
    }
    return 0xffffffffu;
}

static inline uint32_t battery_voltage(void) {
    REG(0x45000100u) |= 1u << 12;
    REG(0x4003A000u) = (REG(0x4003A000u) & ~0xE000u) | 0x8000u;
    REG(0x4003A004u) |= 0x8000u;
    /* Discard the first conversion for settling. Start at stock's 3 V
     * and let the filter converge before painting. Never show the seed
     * or a partial estimate if a conversion stalls. */
    uint32_t voltage = 0x30000u;
    for (unsigned i = 0; i <= 128; ++i) {
        uint32_t sample = battery_sample();
        if (sample > 1023u) { voltage = 0; break; }
        if (i) voltage = battery_update(voltage, sample);
    }
    REG(0xE000E280u) = 1u << 9;
    return voltage;
}
#endif
