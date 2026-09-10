#ifndef RUST_BASE64_H
#define RUST_BASE64_H

#include <stddef.h>
#include <stdint.h>

#define RUST_BASE64_INVALID_ARGUMENT    (-1)
#define RUST_BASE64_BUFFER_TOO_SMALL    (-2)
#define RUST_BASE64_INVALID_DATA        (-3)

/* Return bytes written, or a negative error code above. No nul terminator.
 * Both pointers must be non-null even for zero lengths. Buffers must be valid
 * for the supplied lengths and must not overlap. Discard output on error.
 * Encode uses the standard alphabet with padding; decode requires padding
 * where applicable. The caller owns all buffers; no heap allocation is used.
 */
intptr_t RustBase64Encode(const uint8_t *input, size_t inputLength, uint8_t *output, size_t outputCapacity);
intptr_t RustBase64Decode(const uint8_t *input, size_t inputLength, uint8_t *output, size_t outputCapacity);

#endif
