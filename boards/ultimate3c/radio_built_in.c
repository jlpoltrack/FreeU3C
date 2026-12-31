/* Uses the microcode built into our image (radio_blob_data.S), and never the stock app's copy. */
#include "radio_source.h"

extern const uint8_t radio_blob_start[];

const uint8_t *radio_source(void) {
    return radio_blob_start;
}
