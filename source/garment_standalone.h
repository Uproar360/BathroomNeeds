#ifndef BATHROOM_GARMENT_STANDALONE_H
#define BATHROOM_GARMENT_STANDALONE_H

#include "visual_link.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Built-in standalone 1.0.2.1 garment runtime inside BathroomNeeds.asi.
   Runs automatically whenever normal stock Kerosene.asi (or no Kerosene) is installed,
   and cleanly yields if the optional Shape/Kerosene.asi (+bn6) companion is active.
   Returns 1 if running on verified GTA VI 1.0.2.1, 0 if unsupported/unavailable. */
int bn_local_garment_step(uint64_t ped_a, uint64_t ped_b, const BNFrame *frame,
                          uint64_t wall_ms, BNTelemetry *tel_out);
int bn_local_garment_busy(void);
void bn_local_garment_clear(uint64_t wall_ms);
void bn_local_garment_shutdown(int process_exit);

#ifdef __cplusplus
}
#endif

#endif
