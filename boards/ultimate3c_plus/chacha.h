/* The ChaCha20 block function (RFC 8439): turns a secret start into numbers that nobody can trace back to it. */
#ifndef CHACHA_H
#define CHACHA_H

#include <stdint.h>

/* in: 4 constants, 8 words of key, counter, 3 words of nonce. */
void chacha_block(const uint32_t in[16], uint32_t out[16]);

#endif
