#ifndef COORD_ABI128_NATIVE_H
#define COORD_ABI128_NATIVE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Deliberately absent: there is no portable 128-bit C type here. The
 * Coordination declaration below must be rejected before a bridge is
 * generated. */
int64_t coo_native_fix128(int64_t value);

#ifdef __cplusplus
}
#endif

#endif /* COORD_ABI128_NATIVE_H */
