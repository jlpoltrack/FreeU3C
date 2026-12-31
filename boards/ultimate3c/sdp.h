/* Bluetooth service records (SDP) for the radio core: one for HID, one for Device ID, then zeros as the end. Our own records,
 * built from the HID and Device ID profile specifications; the packing is in docs/analysis/radio.md 6.3. */
#ifndef SDP_H
#define SDP_H

#include <stdint.h>

#include "mode.h"

/* As much as the radio's own default. */
#define SDP_MAX 601U

/* Returns the length, or 0 if the records do not fit in size. */
uint32_t sdp_build(const mode_identity_t *id, uint8_t *out, uint32_t size) __attribute__((warn_unused_result));

#endif
