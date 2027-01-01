/* Exercise the real applet sampling loop with deterministic ADC events. */
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
static uint32_t registers[6], conversions, fail_after, sample, transition;
static volatile uint32_t *reg(uint32_t address) {
    switch (address) {
    case 0x45000100: return &registers[0];
    case 0x4003A000: return &registers[1];
    case 0x4003A004:
        if (transition && (registers[2] & 1u)) registers[2] = 0x8002;
        return &registers[2];
    case 0xE000E280:
        registers[2] = transition ? 0x8000 : 0x8002;
        return &registers[3];
    case 0xE000E200:
        registers[4] = !transition && conversions < fail_after ? 1u << 9 : 0;
        return &registers[4];
    case 0x4003A008:
        registers[5] = (conversions++ ? sample : 1u) << 6;
        return &registers[5];
    default: assert(0); return NULL;
    }
}
#define REG(x) (*reg(x))
#include "../firmware/flashapp_src/battery.h"

static uint32_t stock(uint32_t old, uint32_t raw) {
    int64_t v = ((int64_t)raw * 0xd33300) >> 16;
    return old + (((v - old) * 0xccc) >> 16);
}

int main(void) {
    for (sample = 0; sample < 1024; ++sample) {
        uint32_t v = 0x30000;
        for (int i = 0; i < 128; ++i) {
            assert(battery_update(v, sample) == stock(v, sample));
            v = stock(v, sample);
        }
        conversions = 0;
        fail_after = 129;
        assert(battery_voltage() == v && conversions == 129);
        assert(eco_battery_percent(v) <= 100);
    }
    sample = 800;
    for (fail_after = 0; fail_after < 129; fail_after += 32) {
        conversions = 0;
        assert(!battery_voltage() && conversions == fail_after);
    }
    transition = 1;
    conversions = 0;
    assert(battery_voltage() > 0 && conversions == 129);
    assert(eco_battery_percent(0x21999) == 0);
    assert(eco_battery_percent(0x28000) == 44);
    assert(eco_battery_percent(0x30000) == 100);
    puts("PASS 1024 ADC values, stock filter, settling, stale completion, timeout and percentage limits");
}
