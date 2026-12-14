/*
 * bio_usbports.c: USB host sockets on one BIO core, low and full speed
 *
 * Copyright (c) 2026 Armstrong Subero
 * SPDX-License-Identifier: Apache-2.0
 *
 * See bio_usbports.h. The BIO program is bio_usbports.s, written by
 * gen_usbports.py and assembled into bio_usbports_code.inc.
 *
 * The packet work follows the full speed half of bio_usbh.c: patterns
 * out, samples back, the encoding and decoding here. A low speed socket
 * uses the same full speed program with each bit held for eight bit
 * times, J and K swapped, and the answer decoded against a bit eight
 * times as long.
 */

#include <string.h>

#include "hardware/bio.h"
#include "hardware/gpio.h"
#include "hardware/bio_usbports.h"

#define EV_CMD          (1u << 21)
#define EV_DONE         (1u << 23)

#define T_TRANS         (0u << 28)
#define T_SE0           (1u << 28)
#define T_LINE          (2u << 28)
#define T_PATTERN       (3u << 28)
#define T_SOCKET        (4u << 28)
#define T_LETGO         (5u << 28)
#define F_EXPECT        (1u << 22)
#define F_ACKPKT        (1u << 23)

#define R_COUNT         0x3FFu
#define R_LINE          0x8000u
#define R_TIMEOUT       0x10000u
#define R_ACKED         0x20000u
#define R_DONE          0x40000u
#define R_SHORT         0x100000u

#define PID_OUT         0xE1
#define PID_IN          0x69
#define PID_SOF         0xA5
#define PID_SETUP       0x2D
#define PID_DATA0       0xC3
#define PID_DATA1       0x4B
#define PID_ACK         0xD2
#define PID_NAK         0x5A
#define PID_STALL       0x1E

#define DIV_INT         58      /* 700 MHz / 12 Mbit/s = 58.33 */
#define DIV_FRAC        85
#define T_FULL          350     /* a full speed bit, in sixths of a clock cycle */
#define T_LOW           2800
#define WORDS           512
#define TXWORDS         184     /* the core's send buffer */
#define RXMAX           70      /* PID, 64 bytes, CRC and room */
#define TXMAX           67      /* PID, 64 bytes and CRC */
#define NAK_LIMIT       400     /* frames to keep asking a busy device */
#define TRIES           3

/* answer wait (loop passes) and handshake size (sample words) */
#define WAIT_FULL       90
#define WAIT_LOW        416
#define HS_FULL         11
#define HS_LOW          85

static const uint32_t usbports_code[] = {
#include "bio_usbports_code.inc"
};

typedef struct {
    uint8_t dp, dm, lo, full, ka;
} port_t;

static port_t s_port[BIO_USBP_MAX];
static int s_ports;
static int s_running;
static int s_count;
static uint32_t s_samples[WORDS];
static uint8_t s_bits[4096];
static bio_usbp_stats_t s_stats;

static uint16_t crc16(const uint8_t *d, int n) {
    uint16_t c = 0xFFFF;
    for (int i = 0; i < n; i++) {
        c ^= d[i];
        for (int j = 0; j < 8; j++) {
            c = (c & 1) ? (uint16_t)((c >> 1) ^ 0xA001) : (uint16_t)(c >> 1);
        }
    }
    return (uint16_t)~c;
}

static uint8_t crc5(uint16_t v) {
    uint8_t c = 0x1F;
    for (int i = 0; i < 11; i++) {
        uint8_t b = (uint8_t)((v >> i) & 1);
        c = ((c ^ b) & 1) ? (uint8_t)((c >> 1) ^ 0x14) : (uint8_t)(c >> 1);
    }
    return (uint8_t)(~c & 0x1F);
}

static void token(uint8_t *p, uint8_t pid, uint8_t addr, uint8_t ep) {
    uint16_t v = (uint16_t)((addr & 0x7F) | ((ep & 0xF) << 7));
    p[0] = pid;
    p[1] = (uint8_t)v;
    p[2] = (uint8_t)((v >> 8) | (crc5(v) << 3));
}

static int data_packet(uint8_t *p, int toggle, const uint8_t *d, int n) {
    uint16_t c = crc16(d, n);
    p[0] = toggle ? PID_DATA1 : PID_DATA0;
    if (n > 0) {
        memcpy(p + 1, d, (size_t)n);
    }
    p[1 + n] = (uint8_t)c;
    p[2 + n] = (uint8_t)(c >> 8);
    return n + 3;
}

static void drain(void) {
    while (bio_fifo_level(3) > 0) {
        (void)bio_pop_fifo3();
    }
}

static void push_wait(uint32_t w) {
    for (int i = 0; i < 20000 && bio_fifo_level(3) >= BIO_FIFO_DEPTH; i++) {
    }
    bio_push_fifo3(w);
}

/* pair values of J and K on the socket's two pins, lower pin in bit 0 */
static uint32_t j_of(const port_t *p) {
    uint32_t jpin = p->full ? p->dp : p->dm;
    return jpin == p->lo ? 1u : 2u;
}

// Turns one packet (PID first) into line pattern words: SYNC, the bits
// with stuffing, two bit times of SE0 and one of J, each bit one quantum
// at full speed and eight at low speed. A low speed packet gets one more
// J after it, and lead more in front, for the gap between packets. The
// idle that fills the last word goes in front, or behind when nothing
// will answer.
static int pattern(const port_t *pt, uint32_t *words, int room, const uint8_t *p, int n,
    int behind, int lead) {
    static uint8_t lv[8 + TXMAX * 8 + (8 + TXMAX * 8) / 6 + 8];
    int count = 0, ones = 0, level = 1;
    uint32_t j = j_of(pt), k = 3u - j;
    int stretch = pt->full ? 1 : 8;
    for (int i = 0; i < lead; i++) {
        lv[count++] = (uint8_t)j;
    }
    for (int i = -1; i < n; i++) {
        uint8_t byte = i < 0 ? 0x80 : p[i];
        for (int b = 0; b < 8; b++) {
            if ((byte >> b) & 1) {
                ones++;
            } else {
                level = !level;
                ones = 0;
            }
            lv[count++] = (uint8_t)(level ? j : k);
            if (ones == 6) {
                level = !level;
                ones = 0;
                lv[count++] = (uint8_t)(level ? j : k);
            }
        }
    }
    lv[count++] = 0;
    lv[count++] = 0;
    lv[count++] = (uint8_t)j;
    if (!pt->full) {
        lv[count++] = (uint8_t)j;
    }
    int quanta = count * stretch;
    int pad = (8 - quanta % 8) % 8;
    int nw = (quanta + pad) / 8;
    int lead_q = behind ? 0 : pad;
    if (nw > room) {
        return -1;
    }
    for (int w = 0; w < nw; w++) {
        uint32_t v = 0;
        for (int i = 0; i < 8; i++) {
            int at = w * 8 + i - lead_q;
            uint32_t pair = (at < 0 || at >= quanta) ? j : lv[at / stretch];
            v |= pair << (pt->lo + 2u * (uint32_t)i);
        }
        words[w] = v;
    }
    return nw;
}

static int start(int port, uint32_t header, const uint32_t *w, int nw, int settle) {
    drain();
    bio_event_clear(EV_DONE);
    bio_push_fifo3(header | ((uint32_t)port << 24));
    bio_event_set(EV_CMD);
    for (int i = 0; i < nw; i++) {
        push_wait(w[i]);
    }
    // The words and the core's result share FIFO 3. Before a transaction,
    // whose result comes microseconds later, wait until the core has taken
    // every word, so a word of ours is never read as the result. The other
    // commands are waited on through the done event instead.
    if (settle && nw > 0) {
        for (int i = 0; i < 20000 && bio_fifo_level(3) > 0; i++) {
        }
    }
    return 0;
}

static int pop(uint32_t *w) {
    for (int i = 0; i < 500; i++) {
        if (bio_fifo_level(3) > 0) {
            *w = bio_pop_fifo3();
            return 0;
        }
        bio_usbp_delay_us(10);
    }
    return -1;
}

static int wait_done(uint32_t limit_us) {
    for (uint32_t t = 0; t < limit_us; t += 5) {
        if (bio_fifo_level(3) > 0 || (bio_event_status() & EV_DONE)) {
            return 0;
        }
        bio_usbp_delay_us(5);
    }
    return (bio_fifo_level(3) > 0 || (bio_event_status() & EV_DONE)) ? 0 : -1;
}

// Works out the bytes from the samples: finds the edges, keeps a bit
// clock locked to them, counts the bit times between edges, then takes
// out the SYNC and the stuffed bits. Returns the byte count, or -1.
static int decode(const port_t *pt, int words, int short_last, uint8_t *out, int *loose) {
    static const int16_t at[8] = { -11, 12, 24, 36, 48, 68, 80, 92 };
    uint32_t j = j_of(pt);
    uint32_t state = j;
    int32_t T = pt->full ? T_FULL : T_LOW;
    int minz = pt->full ? 2 : 8;
    int32_t last_t = -72 * 6;
    int32_t phase = 0, zero_t = 0;
    int have_phase = 0, edges = 0, zeros = 0, nbits = 0, ended = 0;

    for (int w = 0; w < words && !ended; w++) {
        int take = (short_last && w == words - 1) ? 5 : 8;
        for (int i = 0; i < take && !ended; i++) {
            uint32_t s = (s_samples[w] >> (pt->lo + 2u * (uint32_t)(take - 1 - i))) & 3u;
            int32_t t = (w == 0 && i == 0) ? 0 : (int32_t)(130 * w + at[i]) * 6;
            int32_t edge;
            int n;
            if (s == 0) {
                if (zeros == 0) {
                    zero_t = t;
                }
                if (++zeros < minz) {
                    continue;
                }
                ended = 1;
                edge = (last_t + zero_t) / 2;
            } else {
                zeros = 0;
                if (s == 3u) {
                    continue;
                }
                if (s == state) {
                    last_t = t;
                    continue;
                }
                edge = (last_t + t) / 2;
            }
            if (!have_phase) {
                if (ended) {
                    return -1;
                }
                have_phase = 1;
                phase = edge;
            } else {
                n = (int)((edge - phase + T / 2) / T);
                if (n < 1) {
                    n = 1;
                }
                if (nbits + n > (int)sizeof(s_bits)) {
                    return -1;
                }
                s_bits[nbits++] = 0;
                for (int b = 1; b < n; b++) {
                    s_bits[nbits++] = 1;
                }
                phase += n * T;
                phase += (edge - phase) / (edges < 6 ? 2 : 4);
            }
            edges++;
            state = s;
            last_t = t;
        }
    }
    if (!ended) {
        return -1;
    }

    int p = 0;
    while (p < nbits && s_bits[p] == 0) {
        p++;
    }
    if (p < 3 || p >= nbits) {
        return -1;
    }
    p++;
    int ones = 1, got = 0, count = 0;
    uint8_t cur = 0;
    for (; p < nbits; p++) {
        if (ones == 6) {
            ones = 0;
            if (s_bits[p]) {
                return -1;
            }
            continue;
        }
        ones = s_bits[p] ? ones + 1 : 0;
        cur |= (uint8_t)(s_bits[p] << got);
        if (++got == 8) {
            if (count >= RXMAX) {
                return -1;
            }
            out[count++] = cur;
            cur = 0;
            got = 0;
        }
    }
    *loose = got;
    return count;
}

/* flags for the caller */
#define X_TIMEOUT       0x100u
#define X_BAD           0x200u
#define X_UNALIGNED     0x80u
#define X_ACKED         0x1000u
#define X_DONE          0x2000u
#define X_LINE          0x4000u

static uint32_t finish(const port_t *pt, uint8_t *rx) {
    uint32_t status = 0, flags = 0;
    s_count = 0;
    if (pop(&status) != 0) {
        return X_TIMEOUT;
    }
    uint32_t n = status & R_COUNT;
    uint32_t i = 0;
    while (i < n) {
        uint32_t level = bio_fifo_level(3);
        if (level == 0) {
            uint32_t w = 0;
            if (pop(&w) != 0) {
                return X_BAD;
            }
            if (i < WORDS) {
                s_samples[i] = w;
            }
            i++;
            continue;
        }
        for (; level > 0 && i < n; level--, i++) {
            uint32_t w = bio_pop_fifo3();
            if (i < WORDS) {
                s_samples[i] = w;
            }
        }
    }
    for (int k = 0; k < 4000 && !(bio_event_status() & EV_DONE); k++) {
        bio_usbp_delay_us(1);
    }
    bio_event_clear(EV_DONE);
    if (status & R_TIMEOUT) {
        flags |= X_TIMEOUT;
    }
    if (status & R_DONE) {
        flags |= X_DONE;
    }
    if (status & R_ACKED) {
        flags |= X_ACKED;
    }
    if (status & R_LINE) {
        flags |= X_LINE | ((status >> 12) & 3u);
    }
    if (n > 0 && pt != NULL) {
        int loose = 0;
        int c = decode(pt, (int)(n > WORDS ? WORDS : n), (status & R_SHORT) != 0, rx, &loose);
        if (c < 0) {
            flags |= X_BAD;
        } else {
            s_count = c;
            if (loose) {
                flags |= X_UNALIGNED;
            }
        }
    }
    return flags;
}

// A command whose whole result is one word: wait for the done event, so
// a header still in the FIFO is never taken for the result.
static int simple(int port, uint32_t header, const uint32_t *w, int nw, uint32_t *flags) {
    uint8_t rx[RXMAX];
    uint32_t t;
    if (!s_running || port < 0 || port >= s_ports) {
        return BIO_USBP_E_CORE;
    }
    start(port, header, w, nw, 0);
    for (t = 0; t < 20000 && !(bio_event_status() & EV_DONE); t += 2) {
        bio_usbp_delay_us(2);
    }
    if (!(bio_event_status() & EV_DONE)) {
        return BIO_USBP_E_CORE;
    }
    *flags = finish(NULL, rx);
    return 0;
}

// One transaction: a token, maybe a DATA packet after it, then the
// answer. ack_after holds back an ACK pattern for a DATA answer.
static int transact(int port, const uint8_t *p1, int n1, const uint8_t *p2, int n2,
    uint32_t fl, uint8_t *rx, uint32_t *status) {
    static uint32_t w[TXWORDS];
    const port_t *pt = &s_port[port];
    int c1 = 0, c2 = 0;
    if (!s_running || port < 0 || port >= s_ports || n2 > TXMAX) {
        return BIO_USBP_E_CORE;
    }
    c1 = pattern(pt, w, TXWORDS, p1, n1, 0, 0);
    if (c1 < 0) {
        return BIO_USBP_E_ARG;
    }
    if (fl & F_ACKPKT) {
        uint8_t ack = PID_ACK;
        c2 = pattern(pt, w + c1, TXWORDS - c1, &ack, 1, 1, pt->full ? 0 : 2);
    } else if (n2 > 0) {
        c2 = pattern(pt, w + c1, TXWORDS - c1, p2, n2, 0, 0);
    }
    if (c2 < 0) {
        return BIO_USBP_E_ARG;
    }
    start(port, T_TRANS | fl | (uint32_t)c1 | ((uint32_t)c2 << 8), w, c1 + c2, 1);
    s_stats.transactions++;
    if (wait_done(10000) != 0) {
        return BIO_USBP_E_CORE;
    }
    *status = finish(pt, rx);
    return 0;
}

static int handshake(uint32_t status, const uint8_t *rx) {
    if (status & X_TIMEOUT) {
        s_stats.timeouts++;
        return BIO_USBP_E_TIMEOUT;
    }
    if ((status & (X_BAD | X_UNALIGNED)) || s_count != 1) {
        s_stats.bad_packets++;
        return BIO_USBP_E_PROTOCOL;
    }
    if (rx[0] == PID_ACK) {
        return BIO_USBP_OK;
    }
    if (rx[0] == PID_NAK) {
        s_stats.naks++;
        return BIO_USBP_NAK;
    }
    if (rx[0] == PID_STALL) {
        return BIO_USBP_E_STALL;
    }
    s_stats.bad_packets++;
    return BIO_USBP_E_PROTOCOL;
}

static int in_result(uint32_t status, const uint8_t *rx, int *toggle, uint8_t *data, int max, int *nak) {
    uint32_t n = (uint32_t)s_count;
    *nak = 0;
    if (status & X_TIMEOUT) {
        s_stats.timeouts++;
        return BIO_USBP_E_TIMEOUT;
    }
    if ((status & (X_BAD | X_UNALIGNED)) || n == 0 || n > RXMAX - 2) {
        s_stats.bad_packets++;
        return BIO_USBP_E_PROTOCOL;
    }
    if (n == 1) {
        if (rx[0] == PID_NAK) {
            s_stats.naks++;
            *nak = 1;
            return 0;
        }
        if (rx[0] == PID_STALL) {
            return BIO_USBP_E_STALL;
        }
        s_stats.bad_packets++;
        return BIO_USBP_E_PROTOCOL;
    }
    if (n < 3 || (rx[0] != PID_DATA0 && rx[0] != PID_DATA1)) {
        s_stats.bad_packets++;
        return BIO_USBP_E_PROTOCOL;
    }
    int len = (int)n - 3;
    if (crc16(rx + 1, len) != (uint16_t)(rx[n - 2] | (rx[n - 1] << 8))) {
        s_stats.crc_errors++;
        return BIO_USBP_E_CRC;
    }
    if ((rx[0] == PID_DATA1) != (*toggle != 0)) {
        // The device sent the last packet again: our ACK did not reach it.
        *nak = 1;
        return 0;
    }
    *toggle ^= 1;
    if (len > max) {
        len = max;
    }
    if (len > 0) {
        memcpy(data, rx + 1, (size_t)len);
    }
    return len;
}

// Sockets

static int set_socket(int port) {
    port_t *pt = &s_port[port];
    uint32_t w[6], flags = 0;
    uint32_t both = (1u << pt->dp) | (1u << pt->dm);
    uint32_t jmask = pt->full ? (1u << pt->dp) : (1u << pt->dm);
    uint32_t samples = pt->full ? 2u : 8u;
    uint32_t eop = 0;
    for (uint32_t i = 0; i < samples; i++) {
        eop |= 3u << (pt->lo + 2u * i);
    }
    w[0] = 1u << pt->dp;
    w[1] = both;
    w[2] = jmask;
    w[3] = eop;
    w[4] = pt->full ? WAIT_FULL : WAIT_LOW;
    w[5] = pt->full ? HS_FULL : HS_LOW;
    return simple(port, T_SOCKET, w, 6, &flags);
}

static int store_keepalive(int port, int on) {
    port_t *pt = &s_port[port];
    uint32_t w[8], flags = 0;
    int n = 0;
    if (on) {
        if (pt->full) {
            uint8_t sof[3];
            token(sof, PID_SOF, 0, 0);
            n = pattern(pt, w, 7, sof, 3, 1, 0);
        } else {
            // An end of packet: SE0 for two low speed bits, then J for one.
            uint32_t j = j_of(pt);
            w[0] = 0;
            w[1] = 0;
            w[2] = 0;
            for (int i = 0; i < 8; i++) {
                w[2] |= j << (pt->lo + 2u * (uint32_t)i);
            }
            n = 3;
        }
        if (n < 0) {
            return BIO_USBP_E_ARG;
        }
    }
    int r = simple(port, T_PATTERN | (uint32_t)n, w, n, &flags);
    if (r == 0) {
        pt->ka = (uint8_t)(on != 0);
    }
    return r;
}

int bio_usbp_load(const uint8_t *dp, const uint8_t *dm, int ports) {
    if (ports < 1 || ports > BIO_USBP_MAX || bio_get_fclk() == 0) {
        return -1;
    }
    for (int i = 0; i < ports; i++) {
        uint32_t lo = dp[i] < dm[i] ? dp[i] : dm[i];
        uint32_t hi = dp[i] < dm[i] ? dm[i] : dp[i];
        if (hi != lo + 1 || lo > 16) {
            return -1;
        }
        s_port[i].dp = dp[i];
        s_port[i].dm = dm[i];
        s_port[i].lo = (uint8_t)lo;
        s_port[i].full = 1;
        s_port[i].ka = 0;
    }
    if (bio_load_code_words(BIO_USBP_CORE, usbports_code, sizeof(usbports_code) / sizeof(usbports_code[0])) != 0) {
        return -1;
    }
    bio_set_divider(BIO_USBP_CORE, DIV_INT, DIV_FRAC);
    bio_event_clear(EV_CMD | EV_DONE);
    s_ports = ports;
    for (int i = 0; i < ports; i++) {
        bio_map_pin(dp[i]);
        bio_map_pin(dm[i]);
        // A pull up left on either line fights the pull down.
        gpio_disable_pulls(dp[i] < 16 ? GPIO_PORT_B : GPIO_PORT_C, dp[i] & 15u);
        gpio_disable_pulls(dm[i] < 16 ? GPIO_PORT_B : GPIO_PORT_C, dm[i] & 15u);
    }
    s_running = 0;
    return 0;
}

void bio_usbp_started(void) {
    drain();
    memset(&s_stats, 0, sizeof(s_stats));
    s_running = 1;
    for (int i = 0; i < s_ports; i++) {
        (void)set_socket(i);
        (void)store_keepalive(i, 0);
    }
}

int bio_usbp_init(const uint8_t *dp, const uint8_t *dm, int ports) {
    bio_stop_cores(1u << BIO_USBP_CORE);
    if (bio_usbp_load(dp, dm, ports) != 0) {
        return -1;
    }
    bio_start_cores(1u << BIO_USBP_CORE);
    bio_usbp_started();
    return 0;
}

void bio_usbp_stop(void) {
    if (!s_running) {
        return;
    }
    bio_stop_cores(1u << BIO_USBP_CORE);
    bio_event_clear(EV_CMD | EV_DONE);
    for (int i = 0; i < s_ports; i++) {
        bio_unmap_pin(s_port[i].dp);
        bio_unmap_pin(s_port[i].dm);
    }
    s_running = 0;
}

int bio_usbp_ports(void) {
    return s_ports;
}

int bio_usbp_line_state(int port) {
    uint32_t flags = 0;
    int r = simple(port, T_LINE, NULL, 0, &flags);
    if (r != 0) {
        return r;
    }
    if (!(flags & X_LINE)) {
        return BIO_USBP_E_CORE;
    }
    switch (flags & 3u) {
    case 1u:
        return BIO_USBP_LINE_LOW;
    case 2u:
        return BIO_USBP_LINE_FULL;
    case 3u:
        return BIO_USBP_LINE_BOTH;
    default:
        return BIO_USBP_LINE_NONE;
    }
}

int bio_usbp_set_speed(int port, int full) {
    if (!s_running || port < 0 || port >= s_ports) {
        return BIO_USBP_E_CORE;
    }
    if (s_port[port].ka) {
        (void)store_keepalive(port, 0);
    }
    s_port[port].full = (uint8_t)(full != 0);
    return set_socket(port);
}

int bio_usbp_speed(int port) {
    return (port >= 0 && port < s_ports) ? s_port[port].full : -1;
}

int bio_usbp_keepalive(int port, int on) {
    if (!s_running || port < 0 || port >= s_ports) {
        return BIO_USBP_E_CORE;
    }
    return store_keepalive(port, on);
}

int bio_usbp_reset_hold(int port) {
    uint32_t flags = 0;
    if (!s_running || port < 0 || port >= s_ports) {
        return BIO_USBP_E_CORE;
    }
    (void)store_keepalive(port, 0);
    return simple(port, T_SE0, NULL, 0, &flags);
}

int bio_usbp_reset_release(int port) {
    uint32_t flags = 0;
    return simple(port, T_LETGO, NULL, 0, &flags);
}

int bio_usbp_bus_reset(int port) {
    int r = bio_usbp_reset_hold(port);
    if (r != 0) {
        return r;
    }
    bio_usbp_delay_us(50000);
    r = bio_usbp_reset_release(port);
    if (r != 0) {
        return r;
    }
    return bio_usbp_keepalive(port, 1);
}

int bio_usbp_setup(int port, uint8_t addr, const uint8_t setup[8]) {
    uint8_t tok[3], dat[11], rx[RXMAX];
    uint32_t status;
    token(tok, PID_SETUP, addr, 0);
    data_packet(dat, 0, setup, 8);
    int r = transact(port, tok, 3, dat, 11, F_EXPECT, rx, &status);
    return r != 0 ? r : handshake(status, rx);
}

int bio_usbp_out(int port, uint8_t addr, uint8_t ep, int toggle, const uint8_t *data, int n) {
    uint8_t tok[3], dat[TXMAX], rx[RXMAX];
    uint32_t status;
    if (n < 0 || n > 64 || (!s_port[port].full && n > 8)) {
        return BIO_USBP_E_ARG;
    }
    token(tok, PID_OUT, addr, ep);
    int len = data_packet(dat, toggle, data, n);
    int r = transact(port, tok, 3, dat, len, F_EXPECT, rx, &status);
    return r != 0 ? r : handshake(status, rx);
}

int bio_usbp_in(int port, uint8_t addr, uint8_t ep, int *toggle, uint8_t *data, int max, int *nak) {
    uint8_t tok[3], rx[RXMAX];
    uint32_t status;
    token(tok, PID_IN, addr, ep);
    *nak = 0;
    int r = transact(port, tok, 3, NULL, 0, F_EXPECT | F_ACKPKT, rx, &status);
    if (r != 0) {
        return r;
    }
    return in_result(status, rx, toggle, data, max, nak);
}

// Control transfers

static int out_stage(int port, uint8_t addr, int toggle, const uint8_t *d, int n) {
    int lost = 0;
    for (int i = 0; i < NAK_LIMIT; i++) {
        int r = bio_usbp_out(port, addr, 0, toggle, d, n);
        if ((r == BIO_USBP_E_TIMEOUT || r == BIO_USBP_E_PROTOCOL) && ++lost < TRIES) {
            s_stats.retries++;
            continue;
        }
        if (r != BIO_USBP_NAK) {
            return r;
        }
        bio_usbp_delay_us(200);
    }
    return BIO_USBP_E_TIMEOUT;
}

static int in_stage(int port, uint8_t addr, int *toggle, uint8_t *d, int max) {
    int quiet = 0;
    for (int i = 0; i < NAK_LIMIT; i++) {
        int nak;
        int r = bio_usbp_in(port, addr, 0, toggle, d, max, &nak);
        if ((r == BIO_USBP_E_TIMEOUT || r == BIO_USBP_E_PROTOCOL || r == BIO_USBP_E_CRC) &&
            ++quiet < TRIES) {
            s_stats.retries++;
            continue;
        }
        if (r < 0 || !nak) {
            return r;
        }
        bio_usbp_delay_us(200);
    }
    return BIO_USBP_E_TIMEOUT;
}

static int control_once(int port, uint8_t addr, int mps, const uint8_t setup[8], uint8_t *data, int len) {
    int r = BIO_USBP_E_TIMEOUT, moved = 0;
    for (int i = 0; i < TRIES; i++) {
        r = bio_usbp_setup(port, addr, setup);
        if (r != BIO_USBP_E_TIMEOUT && r != BIO_USBP_E_PROTOCOL) {
            break;
        }
        s_stats.retries++;
    }
    if (r != BIO_USBP_OK) {
        return r == BIO_USBP_NAK ? BIO_USBP_E_PROTOCOL : r;
    }
    if (len > 0 && (setup[0] & 0x80)) {
        int toggle = 1;
        while (moved < len) {
            uint8_t chunk[64];
            int n = in_stage(port, addr, &toggle, chunk, 64);
            if (n < 0) {
                return n;
            }
            int room = len - moved;
            int take = n < room ? n : room;
            memcpy(data + moved, chunk, (size_t)take);
            moved += take;
            if (n < mps) {
                break;
            }
        }
        r = out_stage(port, addr, 1, NULL, 0);
        return r == BIO_USBP_OK ? moved : r;
    }
    if (len > 0) {
        int toggle = 1;
        while (moved < len) {
            int n = len - moved > mps ? mps : len - moved;
            r = out_stage(port, addr, toggle, data + moved, n);
            if (r != BIO_USBP_OK) {
                return r;
            }
            toggle ^= 1;
            moved += n;
        }
    }
    int toggle = 1;
    uint8_t none[64];
    r = in_stage(port, addr, &toggle, none, 64);
    return r < 0 ? r : moved;
}

int bio_usbp_control(int port, uint8_t addr, int mps0, const uint8_t setup[8], uint8_t *data, int len) {
    int r = BIO_USBP_E_CORE;
    if (mps0 < 8) {
        mps0 = 8;
    }
    for (int i = 0; i < TRIES; i++) {
        r = control_once(port, addr, mps0, setup, data, len);
        if (r >= 0 || r == BIO_USBP_E_STALL || r == BIO_USBP_E_CORE || r == BIO_USBP_E_ARG) {
            return r;
        }
        s_stats.retries++;
    }
    return r;
}

const bio_usbp_stats_t *bio_usbp_stats(void) {
    return &s_stats;
}
