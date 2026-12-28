/* SPDX-License-Identifier: MPL-2.0
 * Minimal freestanding QR Code encoder (ISO/IEC 18004, Byte mode, EC Level L).
 * Supports Version 2 (25x25, up to 32 bytes) and Version 3 (29x29, up to 53 bytes).
 * Zero malloc, zero floating point, suitable for XIP flash on WL82. */
#ifndef S1_QR_H
#define S1_QR_H

#include <stdint.h>
#include <stddef.h>

#define S1_QR_MAX_SIZE   29u
#define S1_QR_MAX_CELLS  (S1_QR_MAX_SIZE * S1_QR_MAX_SIZE)

/* Encode null-terminated ASCII/UTF-8 text into modules_out[y * size + x] (0=light, 1=dark).
 * Returns module side length (25 or 29) on success, or 0 if text is empty/too long. */
uint8_t s1_qr_encode(const char *text, uint8_t *modules_out, size_t cap);

#endif /* S1_QR_H */
