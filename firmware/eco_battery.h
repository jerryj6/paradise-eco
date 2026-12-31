#ifndef ECO_BATTERY_H
#define ECO_BATTERY_H

#include <stdint.h>

/* Display estimate for two AAA cells, from voltage in Q16.16. The estimate
 * is independent of the device's low-voltage protection and shutdown policy. */
static inline uint32_t eco_battery_percent(uint32_t voltage) {
    const uint32_t empty = 0x21999u; /* approximately 2.10 V */
    const uint32_t full = 0x30000u;  /* 3.00 V */
    if (voltage <= empty) return 0u;
    if (voltage >= full) return 100u;
    return (voltage - empty) * 100u / (full - empty);
}

#endif
