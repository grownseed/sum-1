/* SPDX-License-Identifier: MPL-2.0
 * Minimal freestanding QR Code encoder (Byte mode, EC-L, Version 2 & 3). */
#include "s1_qr.h"
#include <stdbool.h>
#include <string.h>

static inline void bit_set(uint8_t *bits, int idx) {
    bits[idx >> 3] |= (uint8_t)(1u << (idx & 7));
}

static inline int bit_get(const uint8_t *bits, int idx) {
    return (bits[idx >> 3] >> (idx & 7)) & 1;
}

static uint8_t gf_mul(uint8_t a, uint8_t b) {
    uint8_t r = 0u;
    for (int i = 0; i < 8; i++) {
        if (b & 1u) r ^= a;
        uint8_t hi = (uint8_t)(a & 0x80u);
        a = (uint8_t)(a << 1);
        if (hi) a ^= 0x1Du; /* x^8 + x^4 + x^3 + x^2 + 1 */
        b >>= 1;
    }
    return r;
}

/* Compute RS generator polynomial of degree n_ec into gen[0..n_ec-1] (leading coeff 1 omitted or gen[0]=1) */
static void rs_compute_ec(const uint8_t *data, int n_data, int n_ec, uint8_t *ec_out) {
    uint8_t gen[16];
    memset(gen, 0, sizeof(gen));
    gen[n_ec - 1] = 1u;
    uint8_t root = 1u;
    for (int i = 0; i < n_ec; i++) {
        for (int j = 0; j < n_ec; j++) {
            gen[j] = gf_mul(gen[j], root);
            if (j + 1 < n_ec) gen[j] ^= gen[j + 1];
        }
        root = gf_mul(root, 0x02u);
    }
    memset(ec_out, 0, (size_t)n_ec);
    for (int i = 0; i < n_data; i++) {
        uint8_t factor = (uint8_t)(data[i] ^ ec_out[0]);
        for (int j = 0; j < n_ec - 1; j++) ec_out[j] = ec_out[j + 1];
        ec_out[n_ec - 1] = 0u;
        for (int j = 0; j < n_ec; j++) {
            ec_out[j] ^= gf_mul(gen[j], factor);
        }
    }
}

static uint16_t format_bits_ec_l(uint8_t mask) {
    /* EC-L = 0b01 */
    uint16_t data = (uint16_t)((0x01u << 3) | (mask & 0x07u));
    uint16_t rem = data;
    for (int i = 0; i < 10; i++) {
        rem = (uint16_t)((rem << 1) ^ ((rem >> 9) * 0x537u));
    }
    return (uint16_t)(((data << 10) | (rem & 0x3FFu)) ^ 0x5412u);
}

static void put_mod(uint8_t *mod, uint8_t *func, int sz, int x, int y, int dark) {
    if (x < 0 || y < 0 || x >= sz || y >= sz) return;
    int idx = y * sz + x;
    mod[idx] = dark ? 1u : 0u;
    bit_set(func, idx);
}

static void draw_finder(uint8_t *mod, uint8_t *func, int sz, int cx, int cy) {
    for (int dy = -4; dy <= 4; dy++) {
        for (int dx = -4; dx <= 4; dx++) {
            int xx = cx + dx, yy = cy + dy;
            if (xx < 0 || yy < 0 || xx >= sz || yy >= sz) continue;
            int adx = (dx < 0) ? -dx : dx;
            int ady = (dy < 0) ? -dy : dy;
            int d = (adx > ady) ? adx : ady;
            int dark = (d != 2 && d != 4) ? 1 : 0;
            put_mod(mod, func, sz, xx, yy, dark);
        }
    }
}

static void draw_align(uint8_t *mod, uint8_t *func, int sz, int cx, int cy) {
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int adx = (dx < 0) ? -dx : dx;
            int ady = (dy < 0) ? -dy : dy;
            int d = (adx > ady) ? adx : ady;
            put_mod(mod, func, sz, cx + dx, cy + dy, d != 1);
        }
    }
}

static void write_format(uint8_t *mod, uint8_t *func, int sz, uint8_t mask) {
    uint16_t bits = format_bits_ec_l(mask);
    /* Top-left copy */
    for (int i = 0; i <= 5; i++) put_mod(mod, func, sz, 8, i, (bits >> i) & 1);
    put_mod(mod, func, sz, 8, 7, (bits >> 6) & 1);
    put_mod(mod, func, sz, 8, 8, (bits >> 7) & 1);
    put_mod(mod, func, sz, 7, 8, (bits >> 8) & 1);
    for (int i = 9; i < 15; i++) put_mod(mod, func, sz, 14 - i, 8, (bits >> i) & 1);
    /* Split copy (bottom-left & top-right) */
    for (int i = 0; i < 8; i++) put_mod(mod, func, sz, sz - 1 - i, 8, (bits >> i) & 1);
    for (int i = 8; i < 15; i++) put_mod(mod, func, sz, 8, sz - 15 + i, (bits >> i) & 1);
    /* Fixed dark module */
    put_mod(mod, func, sz, 8, sz - 8, 1);
}

static int mask_bit(uint8_t mask, int x, int y) {
    switch (mask) {
    case 0: return ((x + y) & 1) == 0;
    case 1: return (y & 1) == 0;
    case 2: return (x % 3) == 0;
    case 3: return ((x + y) % 3) == 0;
    case 4: return (((y / 2) + (x / 3)) & 1) == 0;
    case 5: return (((x * y) % 2) + ((x * y) % 3)) == 0;
    case 6: return ((((x * y) % 2) + ((x * y) % 3)) & 1) == 0;
    default: return ((((x + y) % 2) + ((x * y) % 3)) & 1) == 0;
    }
}

static void push_bits(uint8_t *buf, int *bit_pos, uint32_t val, int nbits) {
    for (int i = nbits - 1; i >= 0; i--) {
        int bp = (*bit_pos)++;
        if ((val >> i) & 1u) {
            buf[bp >> 3] |= (uint8_t)(0x80u >> (bp & 7));
        }
    }
}

uint8_t s1_qr_encode(const char *text, uint8_t *modules_out, size_t cap) {
    if (!text || !modules_out) return 0u;
    size_t len = strlen(text);
    if (len == 0u || len > 53u) return 0u;

    int ver, sz, n_data, n_ec, align_c;
    if (len <= 32u) {
        ver = 2; sz = 25; n_data = 34; n_ec = 10; align_c = 18;
    } else {
        ver = 3; sz = 29; n_data = 55; n_ec = 15; align_c = 22;
    }
    (void)ver;
    if (cap < (size_t)(sz * sz)) return 0u;

    /* 1. Build byte-mode data codewords + padding + RS error correction */
    uint8_t cw[70];
    memset(cw, 0, sizeof(cw));
    int bpos = 0;
    push_bits(cw, &bpos, 0x04u, 4);         /* Byte mode indicator */
    push_bits(cw, &bpos, (uint32_t)len, 8); /* Character count (V1-9: 8 bits) */
    for (size_t i = 0; i < len; i++) {
        push_bits(cw, &bpos, (uint8_t)text[i], 8);
    }
    int max_bits = n_data * 8;
    int term = max_bits - bpos;
    if (term > 4) term = 4;
    push_bits(cw, &bpos, 0u, term);
    while (bpos & 7) push_bits(cw, &bpos, 0u, 1);

    int cw_idx = bpos >> 3;
    uint8_t pad_byte = 0xECu;
    while (cw_idx < n_data) {
        cw[cw_idx++] = pad_byte;
        pad_byte = (pad_byte == 0xECu) ? 0x11u : 0xECu;
    }
    rs_compute_ec(cw, n_data, n_ec, cw + n_data);
    int total_bits = (n_data + n_ec) * 8;

    /* 2. Place function patterns */
    uint8_t is_func[112]; /* ceil(29*29 / 8) = 106 bytes */
    memset(is_func, 0, sizeof(is_func));
    memset(modules_out, 0, (size_t)(sz * sz));

    /* Timing patterns */
    for (int i = 0; i < sz; i++) {
        put_mod(modules_out, is_func, sz, 6, i, (i & 1) == 0);
        put_mod(modules_out, is_func, sz, i, 6, (i & 1) == 0);
    }
    /* Finder patterns (with 1-module white separator) */
    draw_finder(modules_out, is_func, sz, 3, 3);
    draw_finder(modules_out, is_func, sz, sz - 4, 3);
    draw_finder(modules_out, is_func, sz, 3, sz - 4);
    /* Alignment pattern */
    draw_align(modules_out, is_func, sz, align_c, align_c);
    /* Reserve format info cells (written per mask below) */
    write_format(modules_out, is_func, sz, 0u);

    /* 3. Place data + EC bits in standard zig-zag order (unmasked) */
    int bit_i = 0;
    for (int right = sz - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < sz; vert++) {
            for (int j = 0; j < 2; j++) {
                int x = right - j;
                bool upward = (((right + 1) & 2) == 0);
                int y = upward ? (sz - 1 - vert) : vert;
                int idx = y * sz + x;
                if (bit_get(is_func, idx)) continue;
                int dark = 0;
                if (bit_i < total_bits) {
                    dark = (cw[bit_i >> 3] >> (7 - (bit_i & 7))) & 1;
                    bit_i++;
                }
                modules_out[idx] = (uint8_t)dark;
            }
        }
    }

    /* 4. Choose mask 0..7 with lowest run + balance penalty */
    uint8_t best_mask = 0u;
    int best_pen = 0x7FFFFFFF;
    for (uint8_t m = 0u; m < 8u; m++) {
        int pen = 0;
        int dark_cnt = 0;
        for (int y = 0; y < sz; y++) {
            int run_val = -1, run_len = 0;
            for (int x = 0; x < sz; x++) {
                int idx = y * sz + x;
                int v = modules_out[idx] ^ ((!bit_get(is_func, idx) && mask_bit(m, x, y)) ? 1 : 0);
                if (m == 0u) { /* format written later */ }
                dark_cnt += v;
                if (v == run_val) {
                    run_len++;
                    if (run_len == 5) pen += 3;
                    else if (run_len > 5) pen += 1;
                } else {
                    run_val = v;
                    run_len = 1;
                }
            }
        }
        for (int x = 0; x < sz; x++) {
            int run_val = -1, run_len = 0;
            for (int y = 0; y < sz; y++) {
                int idx = y * sz + x;
                int v = modules_out[idx] ^ ((!bit_get(is_func, idx) && mask_bit(m, x, y)) ? 1 : 0);
                if (v == run_val) {
                    run_len++;
                    if (run_len == 5) pen += 3;
                    else if (run_len > 5) pen += 1;
                } else {
                    run_val = v;
                    run_len = 1;
                }
            }
        }
        int k = (dark_cnt * 20) / (sz * sz) - 10;
        if (k < 0) k = -k;
        pen += k * 10;
        if (pen < best_pen) {
            best_pen = pen;
            best_mask = m;
        }
    }

    /* 5. Apply winning mask and write matching EC-L format info */
    for (int y = 0; y < sz; y++) {
        for (int x = 0; x < sz; x++) {
            int idx = y * sz + x;
            if (!bit_get(is_func, idx) && mask_bit(best_mask, x, y)) {
                modules_out[idx] ^= 1u;
            }
        }
    }
    write_format(modules_out, is_func, sz, best_mask);
    return (uint8_t)sz;
}
