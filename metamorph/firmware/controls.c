/* Pins (confirmed on hardware): X/MOD PD9, Y/MOD PC2, FREQ PA3, SAVE PD10, active
 * low with pull-ups. Encoder: TIM3 encoder mode on PC6/PB5 (AF2),
 * clockwise counts up. */
#include "controls.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define GPIOA 0x58020000u
#define GPIOB 0x58020400u
#define GPIOC 0x58020800u
#define GPIOD 0x58020c00u
#define TIM3 0x40000400u
#define LONG_MS 600u

static const struct { uint32_t port; uint8_t pin; } pins[BTN_COUNT] = {
    {GPIOD, 9}, {GPIOC, 2}, {GPIOA, 3}, {GPIOD, 10},
};
static unsigned down_ms[BTN_COUNT];
static uint8_t long_fired[BTN_COUNT], was_down[BTN_COUNT], chorded[BTN_COUNT];
static uint16_t last_count;

static void input_pullup(uint32_t port, unsigned pin)
{
    REG32(port) &= ~(3u << (2u * pin));
    REG32(port + 0x0cu) = (REG32(port + 0x0cu) & ~(3u << (2u * pin))) | (1u << (2u * pin));
}

static void af2(uint32_t port, unsigned pin)
{
    unsigned shift = (pin & 7u) * 4u;
    uint32_t afr = port + (pin < 8u ? 0x20u : 0x24u);
    REG32(afr) = (REG32(afr) & ~(15u << shift)) | (2u << shift);
    REG32(port + 0x0cu) = (REG32(port + 0x0cu) & ~(3u << (2u * pin))) | (1u << (2u * pin));
    REG32(port) = (REG32(port) & ~(3u << (2u * pin))) | (2u << (2u * pin));
}

void controls_init(void)
{
    REG32(RCC + 0xe0u) |= 0xfu;                 /* GPIOA-D */
    (void)REG32(RCC + 0xe0u);
    for (unsigned b = 0; b < BTN_COUNT; ++b) input_pullup(pins[b].port, pins[b].pin);
    input_pullup(GPIOD, 7);                     /* joystick press (read by the engine) */
    REG32(RCC + 0xe8u) |= 1u << 1;              /* TIM3 */
    (void)REG32(RCC + 0xe8u);
    af2(GPIOC, 6);
    af2(GPIOB, 5);
    REG32(TIM3 + 0x00u) = 0;
    REG32(TIM3 + 0x18u) = 0x0101u | (3u << 4) | (3u << 12);
    REG32(TIM3 + 0x20u) = 0;
    REG32(TIM3 + 0x08u) = 3u;
    REG32(TIM3 + 0x2cu) = 0xffffu;
    REG32(TIM3 + 0x00u) = 1u;
    last_count = (uint16_t)REG32(TIM3 + 0x24u);
}

void controls_poll(control_events *e, unsigned elapsed_ms)
{
    uint16_t count = (uint16_t)REG32(TIM3 + 0x24u);
    int d = (int16_t)(uint16_t)(count - last_count);
    last_count = count;
    unsigned downs = 0;
    for (unsigned b = 0; b < BTN_COUNT; ++b)
        downs += !(REG32(pins[b].port + 0x10u) & (1u << pins[b].pin));
    for (unsigned b = 0; b < BTN_COUNT; ++b) {
        int down = !(REG32(pins[b].port + 0x10u) & (1u << pins[b].pin));
        e->press[b] = PRESS_NONE;
        e->held[b] = down;
        if (down) {
            if (!was_down[b]) { down_ms[b] = 0; long_fired[b] = 0; chorded[b] = 0; }
            down_ms[b] += elapsed_ms;
            if (d || downs > 1u) chorded[b] = 1;
            if (!long_fired[b] && !chorded[b] && down_ms[b] >= LONG_MS) { long_fired[b] = 1; e->press[b] = PRESS_LONG; }
        } else if (was_down[b] && !long_fired[b] && !chorded[b]) {
            e->press[b] = PRESS_SHORT;
        }
        was_down[b] = (uint8_t)down;
    }
    e->encoder_raw = d;
    /* Acceleration: slow turns give single steps, fast turns scale up. */
    int mag = d < 0 ? -d : d;
    e->encoder = d * (mag <= 2 ? 1 : (mag <= 6 ? 2 : 5));
}
