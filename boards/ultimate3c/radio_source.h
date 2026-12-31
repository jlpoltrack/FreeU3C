/* Where the radio core's microcode comes from. The build picks one: radio_in_place.c or radio_built_in.c. */
#ifndef RADIO_SOURCE_H
#define RADIO_SOURCE_H

#include <stdint.h>

#define RADIO_BLOB_SIZE 7988U /* the same bytes in stock v1.00 and v1.01 */

/* The whole blob, or NULL if there is none. */
const uint8_t *radio_source(void) __attribute__((warn_unused_result));

#endif
