/* Register-level USB MIDI device for the STM32H750 OTG2 full-speed core
 * (Synopsys DWC2; register map from RM0433 / the CMSIS device header).
 * Control endpoint 0 (64 bytes) and bulk endpoints 1 OUT / 1 IN (64 bytes).
 * Descriptors follow the USB Device Class Definition for MIDI Devices 1.0. */
#include "usb_midi.h"
#include "victor_dev.h"

#define RCC 0x58024400u
#define PWR_CR3 0x5802480cu
#define GPIOA 0x58020000u
#define OTG 0x40080000u
#define GOTGCTL (OTG + 0x000u)
#define GAHBCFG (OTG + 0x008u)
#define GUSBCFG (OTG + 0x00cu)
#define GRSTCTL (OTG + 0x010u)
#define GINTSTS (OTG + 0x014u)
#define GINTMSK (OTG + 0x018u)
#define GRXSTSP (OTG + 0x020u)
#define GRXFSIZ (OTG + 0x024u)
#define DIEPTXF0 (OTG + 0x028u)
#define GCCFG (OTG + 0x038u)
#define DIEPTXF1 (OTG + 0x104u)
#define DCFG (OTG + 0x800u)
#define DCTL (OTG + 0x804u)
#define DIEPMSK (OTG + 0x810u)
#define DOEPMSK (OTG + 0x814u)
#define DAINT (OTG + 0x818u)
#define DAINTMSK (OTG + 0x81cu)
#define DIEPEMPMSK (OTG + 0x834u)
#define DIEPCTL(n) (OTG + 0x900u + 0x20u * (n))
#define DIEPINT(n) (OTG + 0x908u + 0x20u * (n))
#define DIEPTSIZ(n) (OTG + 0x910u + 0x20u * (n))
#define DTXFSTS(n) (OTG + 0x918u + 0x20u * (n))
#define DOEPCTL(n) (OTG + 0xb00u + 0x20u * (n))
#define DOEPINT(n) (OTG + 0xb08u + 0x20u * (n))
#define DOEPTSIZ(n) (OTG + 0xb10u + 0x20u * (n))
#define PCGCCTL (OTG + 0xe00u)
#define FIFO(n) (OTG + 0x1000u + 0x1000u * (n))

volatile uint32_t usb_midi_resets, usb_midi_setups, usb_midi_rx_packets, usb_midi_tx_packets;

/* ---- descriptors ---- */

static const uint8_t device_desc[18] = {
    18, 1, 0x00, 0x02, 0, 0, 0, 64,
    0x09, 0x12, 0x0f, 0x00,      /* VID 0x1209 (pid.codes), PID 0x000F (test range) */
    0x00, 0x01, 1, 2, 3, 1,
};

static const uint8_t config_desc[101] = {
    9, 2, 101, 0, 2, 1, 0, 0x80, 50,                 /* 2 interfaces, bus powered, 100 mA */
    9, 4, 0, 0, 0, 1, 1, 0, 0,                       /* Audio Control interface */
    9, 0x24, 1, 0x00, 0x01, 9, 0, 1, 1,              /* AC header, 1 streaming interface (1) */
    9, 4, 1, 0, 2, 1, 3, 0, 0,                       /* MIDI Streaming interface, 2 endpoints */
    7, 0x24, 1, 0x00, 0x01, 65, 0,                   /* MS header, total 65 */
    6, 0x24, 2, 1, 1, 0,                             /* MIDI IN jack, embedded, id 1 */
    6, 0x24, 2, 2, 2, 0,                             /* MIDI IN jack, external, id 2 */
    9, 0x24, 3, 1, 3, 1, 2, 1, 0,                    /* MIDI OUT jack, embedded, id 3 <- 2 */
    9, 0x24, 3, 2, 4, 1, 1, 1, 0,                    /* MIDI OUT jack, external, id 4 <- 1 */
    9, 5, 0x01, 2, 64, 0, 0, 0, 0,                   /* EP1 OUT bulk 64 */
    5, 0x25, 1, 1, 1,                                /* -> embedded IN jack 1 */
    9, 5, 0x81, 2, 64, 0, 0, 0, 0,                   /* EP1 IN bulk 64 */
    5, 0x25, 1, 1, 3,                                /* <- embedded OUT jack 3 */
};

static const char *const strings[4] = {0, "Victor Metamorph", "VICTOR METAMORPH", "0001"};

/* ---- rings (packets of 4 bytes) ---- */

#define RING 256u        /* receive: flow-controlled (OUT re-armed only with room) */
#define TX_RING 1024u    /* transmit: a whole patch (~940 packets) fits */
static volatile uint32_t rx_ring[RING], tx_ring[TX_RING];
static volatile unsigned rx_head, rx_tail, tx_head, tx_tail;
static volatile int configured, tx_busy, rx_paused;

static void ep1_out_arm(void);

int usb_midi_configured(void) { return configured; }

int usb_midi_read(uint8_t p[4])
{
    if (rx_tail == rx_head) return 0;
    uint32_t v = rx_ring[rx_tail % RING];
    rx_tail = rx_tail + 1u;
    if (rx_paused && RING - (rx_head - rx_tail) >= 32u) {   /* room again: accept data */
        __asm volatile ("cpsid i" ::: "memory");
        if (rx_paused) { rx_paused = 0; ep1_out_arm(); }
        __asm volatile ("cpsie i" ::: "memory");
    }
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
    return 1;
}

static void kick_tx(void);

int usb_midi_write(const uint8_t p[4])
{
    if (!configured || tx_head - tx_tail >= TX_RING) return 0;
    tx_ring[tx_head % TX_RING] = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    __asm volatile ("dmb" ::: "memory");
    tx_head = tx_head + 1u;
    __asm volatile ("cpsid i" ::: "memory");
    kick_tx();
    __asm volatile ("cpsie i" ::: "memory");
    return 1;
}

/* ---- endpoint helpers ---- */

static void write_fifo(unsigned ep, const uint8_t *data, unsigned len)
{
    for (unsigned i = 0; i < len; i += 4) {
        uint32_t w = 0;
        for (unsigned k = 0; k < 4 && i + k < len; ++k) w |= (uint32_t)data[i + k] << (8u * k);
        REG32(FIFO(ep)) = w;
    }
}

/* EP0 IN data stage (up to 127 bytes in one transfer; TxFIFO 0 holds 256). */
static void ep0_send(const uint8_t *data, unsigned len)
{
    unsigned packets = len ? (len + 63u) / 64u : 1u;
    REG32(DIEPTSIZ(0)) = (packets << 19) | len;
    REG32(DIEPCTL(0)) |= (1u << 31) | (1u << 26);        /* EPENA, CNAK */
    if (len) write_fifo(0, data, len);
}

static void ep0_out_arm(void)
{
    REG32(DOEPTSIZ(0)) = (3u << 29) | (1u << 19) | 64u;  /* STUPCNT 3, 1 packet */
    REG32(DOEPCTL(0)) |= (1u << 31) | (1u << 26);
}

static void ep0_stall(void)
{
    REG32(DIEPCTL(0)) |= 1u << 21;
    REG32(DOEPCTL(0)) |= 1u << 21;
}

static void ep1_out_arm(void)
{
    REG32(DOEPTSIZ(1)) = (1u << 19) | 64u;
    REG32(DOEPCTL(1)) |= (1u << 31) | (1u << 26);
}

volatile uint32_t usb_midi_tx_recoveries, usb_midi_tx_lost_irqs, usb_midi_reconnects;
static uint32_t tx_busy_since, tx_busy_rx;   /* when the IN packet started, rx count then */
static uint8_t tx_pkt[64];            /* IN packet in flight (written by the TXFE interrupt) */
static unsigned tx_pkt_len;

/* Self-healing IN path. The DWC2 IN endpoint was seen wedging in two ways
  : disabled with the packet still in its FIFO, or enabled but
   NAKing every IN token with the packet in its FIFO. A transfer normally
   completes within ~1 ms of the host polling, so one pending for 10 ms is
   reset (NAK, disable, flush) and resent. A rare duplicate packet is harmless;
   a hung port is not. Interrupts must be off. */
#define TX_TIMEOUT_CYCLES 4000000u            /* 10 ms at 400 MHz */
static uint32_t tx_started;

static void tx_rearm(void)
{
    REG32(DIEPTSIZ(1)) = (1u << 19) | tx_pkt_len;
    REG32(DIEPCTL(1)) |= (1u << 31) | (1u << 26);   /* EPENA, CNAK */
    REG32(DIEPEMPMSK) |= 1u << 1;                    /* the TXFE interrupt writes the data */
    tx_started = victor_cycles();
}

static void tx_check(void)
{
    if (!configured || !tx_busy) return;
    if (REG32(DIEPINT(1)) & 1u) {                                   /* completion pending in the IRQ */
        if (victor_cycles() - tx_started < TX_TIMEOUT_CYCLES) return;
        /* Pending for 10 ms: the interrupt missed it (seen as a
           port that received but never sent again). Treat it as done. */
        REG32(DIEPINT(1)) = 1u;
        tx_busy = 0;
        ++usb_midi_tx_lost_irqs;
        return;
    }
    if (victor_cycles() - tx_started < TX_TIMEOUT_CYCLES) return;
    ++usb_midi_tx_recoveries;
    REG32(DIEPEMPMSK) &= ~(1u << 1);
    if (REG32(DIEPCTL(1)) & (1u << 31)) {                           /* disable: NAK first, then EPDIS */
        REG32(DIEPCTL(1)) |= 1u << 27;
        for (uint32_t n = 0; n < 20000u && !(REG32(DIEPINT(1)) & (1u << 6)); ++n) { }   /* INEPNE */
        REG32(DIEPCTL(1)) |= (1u << 30) | (1u << 27);
        for (uint32_t n = 0; n < 20000u && !(REG32(DIEPINT(1)) & (1u << 1)); ++n) { }   /* EPDISD */
    }
    REG32(DIEPINT(1)) = 0xffffu & ~(1u << 7);
    REG32(GRSTCTL) = (1u << 6) | (1u << 5);                         /* flush TxFIFO 1 */
    for (uint32_t n = 0; n < 100000u && (REG32(GRSTCTL) & (1u << 5)); ++n) { }
    tx_rearm();                                                     /* resend the same packet */
}

static void kick_tx(void)
{
    tx_check();
    if (!configured || tx_busy || tx_head == tx_tail) return;
    unsigned n = 0;
    while (n < 64u && tx_tail != tx_head) {
        uint32_t v = tx_ring[tx_tail % TX_RING];
        tx_tail = tx_tail + 1u;
        tx_pkt[n++] = (uint8_t)v; tx_pkt[n++] = (uint8_t)(v >> 8); tx_pkt[n++] = (uint8_t)(v >> 16); tx_pkt[n++] = (uint8_t)(v >> 24);
        ++usb_midi_tx_packets;
    }
    tx_pkt_len = n;
    tx_busy = 1;
    tx_busy_since = victor_cycles();
    tx_busy_rx = usb_midi_rx_packets;
    tx_rearm();
}

/* Last resort (main loop): the host keeps sending but our IN packet has
   not gone out for 1 s -> disconnect (pull-up off) and reconnect, so the
   host enumerates again; unplugging the cable cleared this state
  . Needs host traffic meanwhile, so an idle port that no
   application reads never triggers it; at most once per 3 s. */
static void reconnect_if_wedged(void)
{
    static uint32_t last;
    if (!configured || !tx_busy) return;
    uint32_t now = victor_cycles();
    if (now - tx_busy_since < 400000000u || usb_midi_rx_packets == tx_busy_rx) return;
    if (usb_midi_reconnects && now - last < 1200000000u) return;
    last = now;
    ++usb_midi_reconnects;
    __asm volatile ("cpsid i" ::: "memory");
    configured = 0;
    tx_busy = 0;
    tx_tail = tx_head;                                   /* drop the stuck replies */
    REG32(DIEPEMPMSK) = 0;
    __asm volatile ("cpsie i" ::: "memory");
    REG32(DCTL) |= 1u << 1;                              /* SDIS: pull-up off, the host sees a detach */
    victor_delay_us(30000);
    REG32(DCTL) &= ~(1u << 1);                           /* attach: bus reset and enumeration follow */
}

static void configure_endpoints(void)
{
    /* EP1 IN: bulk, 64, TxFIFO 1, DATA0; EP1 OUT: bulk, 64. */
    REG32(DIEPCTL(1)) = (1u << 28) | (1u << 22) | (2u << 18) | (1u << 15) | 64u;
    REG32(DOEPCTL(1)) = (1u << 28) | (2u << 18) | (1u << 15) | 64u;
    REG32(DAINTMSK) = (1u << 0) | (1u << 1) | (1u << 16) | (1u << 17);
    tx_busy = 0;
    rx_paused = 0;
    configured = 1;
    ep1_out_arm();
    kick_tx();
}

/* ---- control requests ---- */

/* EP1 IN back to a clean state (host reset its pipe): disable it if busy,
   flush its FIFO, DATA0, and restart sending from the ring. */
static void endpoint_in_reset(void)
{
    if (REG32(DIEPCTL(1)) & (1u << 31)) {
        REG32(DIEPCTL(1)) |= 1u << 27;                              /* SNAK */
        REG32(DIEPCTL(1)) |= 1u << 30;                              /* EPDIS */
        for (uint32_t n = 0; n < 100000u && (REG32(DIEPCTL(1)) & (1u << 31)); ++n) { }
        REG32(DIEPINT(1)) = 1u << 1;                                /* EPDISD */
    }
    REG32(GRSTCTL) = (1u << 6) | (1u << 5);                         /* flush TxFIFO 1 */
    for (uint32_t n = 0; n < 100000u && (REG32(GRSTCTL) & (1u << 5)); ++n) { }
    REG32(DIEPCTL(1)) |= (1u << 28) | (1u << 26);                   /* SD0PID, CNAK */
    REG32(DIEPEMPMSK) &= ~(1u << 1);
    tx_busy = 0;
    kick_tx();
}

static uint8_t setup[8];
static uint8_t ep0_buf[128];

static void handle_setup(void)
{
    ++usb_midi_setups;
    uint8_t type = setup[0], req = setup[1];
    uint16_t value = (uint16_t)(setup[2] | setup[3] << 8), length = (uint16_t)(setup[6] | setup[7] << 8);
    if ((type & 0x60u) == 0) {                           /* standard */
        switch (req) {
        case 6: {                                        /* GET_DESCRIPTOR */
            const uint8_t *d = 0;
            unsigned len = 0;
            uint8_t kind = (uint8_t)(value >> 8), index = (uint8_t)value;
            if (kind == 1) { d = device_desc; len = sizeof device_desc; }
            else if (kind == 2) { d = config_desc; len = sizeof config_desc; }
            else if (kind == 3) {
                if (index == 0) { ep0_buf[0] = 4; ep0_buf[1] = 3; ep0_buf[2] = 0x09; ep0_buf[3] = 0x04; len = 4; }
                else if (index < 4) {
                    const char *s = strings[index];
                    unsigned n = 0;
                    while (s[n] && n < 60u) { ep0_buf[2 + 2 * n] = (uint8_t)s[n]; ep0_buf[3 + 2 * n] = 0; ++n; }
                    ep0_buf[0] = (uint8_t)(2 + 2 * n); ep0_buf[1] = 3;
                    len = 2 + 2 * n;
                } else { ep0_stall(); return; }
                d = ep0_buf;
            } else { ep0_stall(); return; }
            if (len > length) len = length;
            if (d != ep0_buf) for (unsigned i = 0; i < len; ++i) ep0_buf[i] = d[i];
            ep0_send(ep0_buf, len);
            ep0_out_arm();                               /* status stage (host ZLP) */
            return;
        }
        case 5:                                          /* SET_ADDRESS */
            REG32(DCFG) = (REG32(DCFG) & ~(0x7fu << 4)) | ((value & 0x7fu) << 4);
            ep0_send(0, 0);
            ep0_out_arm();
            return;
        case 9:                                          /* SET_CONFIGURATION */
            if (value) configure_endpoints(); else configured = 0;
            ep0_send(0, 0);
            ep0_out_arm();
            return;
        case 8:                                          /* GET_CONFIGURATION */
            ep0_buf[0] = (uint8_t)configured;
            ep0_send(ep0_buf, 1);
            ep0_out_arm();
            return;
        case 0:                                          /* GET_STATUS */
            ep0_buf[0] = 0; ep0_buf[1] = 0;
            ep0_send(ep0_buf, length < 2 ? length : 2);
            ep0_out_arm();
            return;
        case 1:                                          /* CLEAR_FEATURE */
            if ((type & 0x1fu) == 2 && value == 0) {     /* ENDPOINT_HALT: reset data toggle */
                uint8_t ep = setup[4];
                if (ep == 0x81u) endpoint_in_reset();
                else if (ep == 0x01u) REG32(DOEPCTL(1)) |= 1u << 28;   /* SD0PID */
            }
            ep0_send(0, 0);
            ep0_out_arm();
            return;
        case 11:                                         /* SET_INTERFACE (alt 0 only) */
            endpoint_in_reset();
            REG32(DOEPCTL(1)) |= 1u << 28;
            ep0_send(0, 0);
            ep0_out_arm();
            return;
        case 3:                                          /* SET_FEATURE */
            ep0_send(0, 0);
            ep0_out_arm();
            return;
        case 10:                                         /* GET_INTERFACE */
            ep0_buf[0] = 0;
            ep0_send(ep0_buf, 1);
            ep0_out_arm();
            return;
        }
    }
    ep0_stall();
    ep0_out_arm();
}

/* ---- interrupt ---- */

static void bus_reset(void)
{
    ++usb_midi_resets;
    configured = 0;
    tx_busy = 0;
    REG32(DCFG) &= ~(0x7fu << 4);
    REG32(DAINTMSK) = (1u << 0) | (1u << 16);
    REG32(DOEPMSK) = (1u << 3) | (1u << 0);              /* STUP, XFRC */
    REG32(DIEPMSK) = 1u << 0;                            /* XFRC */
    REG32(DIEPEMPMSK) = 0;
    REG32(GRSTCTL) = (0x10u << 6) | (1u << 5);           /* flush all TxFIFOs */
    while (REG32(GRSTCTL) & (1u << 5)) { }
    REG32(GRSTCTL) = 1u << 4;                            /* flush RxFIFO */
    while (REG32(GRSTCTL) & (1u << 4)) { }
    ep0_out_arm();
}

void OTG_FS_IRQHandler(void)
{
    uint32_t s = REG32(GINTSTS) & REG32(GINTMSK);
    if (s & (1u << 12)) { REG32(GINTSTS) = 1u << 12; bus_reset(); }           /* USBRST */
    if (s & (1u << 13)) {                                                      /* ENUMDNE */
        REG32(GINTSTS) = 1u << 13;
        REG32(DIEPCTL(0)) &= ~3u;                                              /* MPSIZ 64 */
        REG32(DCTL) |= 1u << 8;                                                /* CGINAK */
    }
    while (REG32(GINTSTS) & (1u << 4)) {                                       /* RXFLVL */
        uint32_t st = REG32(GRXSTSP);
        unsigned ep = st & 15u, count = (st >> 4) & 0x7ffu, kind = (st >> 17) & 15u;
        if (kind == 6) {                                                       /* SETUP data */
            uint32_t w0 = REG32(FIFO(0)), w1 = REG32(FIFO(0));
            for (int i = 0; i < 4; ++i) { setup[i] = (uint8_t)(w0 >> (8 * i)); setup[4 + i] = (uint8_t)(w1 >> (8 * i)); }
        } else if (kind == 2 && count) {                                       /* OUT data */
            for (unsigned i = 0; i < count; i += 4) {
                uint32_t w = REG32(FIFO(0));
                if (ep == 1 && (w & 0x0fu) != 0 && rx_head - rx_tail < RING) {   /* CIN 0 = padding */
                    rx_ring[rx_head % RING] = w;
                    rx_head = rx_head + 1u;
                    ++usb_midi_rx_packets;
                }
            }
        }
    }
    if (s & (1u << 19)) {                                                      /* OEPINT */
        uint32_t d = REG32(DAINT) >> 16;
        if (d & 1u) {
            uint32_t i = REG32(DOEPINT(0));
            REG32(DOEPINT(0)) = i;
            if (i & (1u << 3)) handle_setup();                                 /* STUP */
            else if (i & 1u) ep0_out_arm();
        }
        if (d & 2u) {
            uint32_t i = REG32(DOEPINT(1));
            REG32(DOEPINT(1)) = i;
            /* Flow control: leave EP1 OUT NAKing until the main loop has
               drained the ring (usb_midi_read re-arms it). */
            if (i & 1u) {
                if (RING - (rx_head - rx_tail) >= 32u) ep1_out_arm();
                else rx_paused = 1;
            }
        }
    }
    if (s & (1u << 18)) {                                                      /* IEPINT */
        uint32_t d = REG32(DAINT) & 0xffffu;
        if (d & 1u) REG32(DIEPINT(0)) = REG32(DIEPINT(0));
        if (d & 2u) {
            uint32_t i = REG32(DIEPINT(1));
            if ((i & (1u << 7)) && (REG32(DIEPEMPMSK) & (1u << 1))) {    /* TXFE: write the packet */
                if ((REG32(DTXFSTS(1)) & 0xffffu) >= (tx_pkt_len + 3u) / 4u) {
                    write_fifo(1, tx_pkt, tx_pkt_len);
                    REG32(DIEPEMPMSK) &= ~(1u << 1);
                }
            }
            REG32(DIEPINT(1)) = i & ~(1u << 7);                          /* TXFE is status, not a flag */
            if (i & 1u) { tx_busy = 0; kick_tx(); }
        }
    }
    if (s & (1u << 11)) REG32(GINTSTS) = 1u << 11;                             /* USBSUSP */
}

void usb_midi_init(void)
{
    REG32(PWR_CR3) |= 1u << 24;                          /* USB33DEN: voltage detector (also set in clocks_init) */
    for (uint32_t n = 0; n < 100u && !(REG32(PWR_CR3) & (1u << 26)); ++n) victor_delay_us(1000);   /* USB33RDY, up to 100 ms */
    REG32(RCC + 0x00u) |= 1u << 12;                      /* HSI48ON, as the ROM DFU loader leaves it */
    for (uint32_t n = 0; n < 100u && !(REG32(RCC + 0x00u) & (1u << 13)); ++n) victor_delay_us(100);
    REG32(RCC + 0x54u) = (REG32(RCC + 0x54u) & ~(3u << 20)) | (2u << 20);   /* D2CCIP2R.USBSEL = PLL3Q */
    REG32(RCC + 0xe0u) |= 1u;                            /* GPIOA */
    for (unsigned pin = 11; pin <= 12; ++pin) {
        unsigned sh = (pin & 7u) * 4u;
        REG32(GPIOA + 0x24u) = (REG32(GPIOA + 0x24u) & ~(15u << sh)) | (10u << sh);
        REG32(GPIOA + 0x08u) |= 3u << (2u * pin);
        REG32(GPIOA) = (REG32(GPIOA) & ~(3u << (2u * pin))) | (2u << (2u * pin));
    }
    REG32(RCC + 0x7cu) |= 1u << 27;                      /* reset the core (ROM DFU used it) */
    REG32(RCC + 0x7cu) &= ~(1u << 27);
    REG32(RCC + 0xd8u) |= 1u << 27;                      /* AHB1ENR.USB2OTGFSEN */
    (void)REG32(RCC + 0xd8u);

    /* Order as ST's driver (USB_CoreInit / USB_SetCurrentMode): select the
       FS PHY, reset the core, power the transceiver, then force device mode
       and wait until the core reports it (GINTSTS.CMOD = 0). From a cold boot
       the earlier order (force device with the transceiver still off, no
       check) left the core in host mode: DCTL.SDIS stayed set and the host
       never saw the device. After the ROM DFU loader it worked
       only because the loader had brought the core up first. */
    REG32(GUSBCFG) |= 1u << 6;                           /* PHYSEL: embedded FS PHY */
    for (uint32_t n = 0; n < 100u && !(REG32(GRSTCTL) & (1u << 31)); ++n) victor_delay_us(100);   /* AHBIDL */
    REG32(GRSTCTL) |= 1u;                                /* core soft reset */
    for (uint32_t n = 0; n < 100u && (REG32(GRSTCTL) & 1u); ++n) victor_delay_us(100);
    victor_delay_us(10);
    REG32(GCCFG) = 1u << 16;                             /* PWRDWN off (PHY on), no VBUS detect */
    REG32(GUSBCFG) = (REG32(GUSBCFG) & ~((1u << 29) | (1u << 30) | (15u << 10))) |
                     (1u << 30) | (6u << 10) | (1u << 6);   /* force device, TRDT 6, FS PHY */
    for (uint32_t n = 0; n < 50u && (REG32(GINTSTS) & 1u); ++n) victor_delay_us(1000);   /* CMOD -> device */
    victor_delay_us(25000);
    REG32(GOTGCTL) |= (1u << 6) | (1u << 7);             /* B-session valid override */
    REG32(PCGCCTL) = 0;
    REG32(DCFG) = 3u;                                    /* full speed, internal PHY */
    REG32(GRXFSIZ) = 128;                                /* words */
    REG32(DIEPTXF0) = (64u << 16) | 128u;                /* EP0 TxFIFO: 64 words at 128 */
    REG32(DIEPTXF1) = (64u << 16) | 192u;                /* EP1 TxFIFO: 64 words at 192 */
    REG32(GINTSTS) = 0xffffffffu;
    REG32(GINTMSK) = (1u << 4) | (1u << 11) | (1u << 12) | (1u << 13) | (1u << 18) | (1u << 19);
    REG32(GAHBCFG) = 1u;                                 /* global interrupt enable */
    *(volatile uint8_t *)(uintptr_t)(0xe000e400u + 101u) = 0xc0u;   /* low priority (audio first) */
    REG32(0xe000e100u + 4u * (101u / 32u)) = 1u << (101u % 32u);
    REG32(DCTL) &= ~(1u << 1);                           /* SDIS off: connect */
}

/* ---- MIDI helpers ---- */

void usb_midi_send_short(uint8_t status, uint8_t d1, uint8_t d2)
{
    uint8_t p[4] = {(uint8_t)(status >> 4), status, d1, d2};
    usb_midi_write(p);
}

int usb_midi_send_sysex(const uint8_t *m, unsigned len)
{
    if (!configured || TX_RING - (tx_head - tx_tail) < (len + 2u) / 3u + 1u) return 0;
    unsigned i = 0;
    while (len - i > 3u) {
        uint8_t p[4] = {0x04, m[i], m[i + 1], m[i + 2]};
        usb_midi_write(p);
        i += 3;
    }
    unsigned rest = len - i;
    uint8_t p[4] = {(uint8_t)(0x04 + rest), m[i], rest > 1 ? m[i + 1] : 0, rest > 2 ? m[i + 2] : 0};
    usb_midi_write(p);
    return 1;
}

int usb_midi_poll(uint8_t *buf, unsigned size, uint8_t *status, uint8_t *d1, uint8_t *d2)
{
    __asm volatile ("cpsid i" ::: "memory");
    kick_tx();                                           /* also re-arms a stuck IN transfer */
    __asm volatile ("cpsie i" ::: "memory");
    reconnect_if_wedged();
    static unsigned n;
    uint8_t p[4];
    while (usb_midi_read(p)) {
        unsigned cin = p[0] & 15u;
        if (cin == 4 || (cin >= 5 && cin <= 7)) {       /* SysEx start/continue, or end with 1-3 bytes */
            unsigned count = cin == 4 ? 3u : cin - 4u;
            for (unsigned k = 0; k < count; ++k) {
                uint8_t b = p[1 + k];
                if (b == 0xf0) n = 0;
                if (n < size) buf[n++] = b;
                if (b == 0xf7) { unsigned len = n; n = 0; if (len <= size) return (int)len; }
            }
        } else if (cin >= 8 && cin <= 14) {              /* channel voice messages */
            *status = p[1]; *d1 = p[2]; *d2 = p[3];
            return -1;
        } else if (cin == 15 && p[1] >= 0xf8) {          /* realtime (clock, start, stop) */
            *status = p[1]; *d1 = 0; *d2 = 0;
            return -1;
        }
    }
    return 0;
}

void usb_midi_disconnect(void)
{
    REG32(DCTL) |= 1u << 1;                              /* SDIS: pull-up off */
    victor_delay_us(300000u);
}
