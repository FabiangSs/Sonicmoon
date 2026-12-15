/*
 * Sonicmoon LV2 runtime — realtime-safe chain of loaded instances.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The chain does no allocation, no file I/O and takes no locks in run().
 * Instances are created, activated and removed on the control thread only.
 * Nothing in this stage calls the chain from the production audio path.
 */

#ifndef SONICMOON_LV2_CHAIN_H
#define SONICMOON_LV2_CHAIN_H

#include "lv2_host.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SONICMOON_LV2_CHAIN_MAX_INSTANCES 8

typedef struct sonicmoon_lv2_chain sonicmoon_lv2_chain;

sonicmoon_lv2_chain *sonicmoon_lv2_chain_new(uint32_t max_block_size);
void sonicmoon_lv2_chain_free(sonicmoon_lv2_chain *chain);

/* Add an activated instance. The chain does not own it: free the instance after
 * removing it and after the audio thread stopped. Control thread only. */
sonicmoon_lv2_status sonicmoon_lv2_chain_add(sonicmoon_lv2_chain *chain,
                                             sonicmoon_lv2_instance *instance);

/* Drop every instance reference. Call it only when the audio thread is stopped
 * or the chain is bypassed, so it never frees memory that run() can still use. */
sonicmoon_lv2_status sonicmoon_lv2_chain_remove_all(sonicmoon_lv2_chain *chain);

unsigned sonicmoon_lv2_chain_count(const sonicmoon_lv2_chain *chain);

void sonicmoon_lv2_chain_set_bypass(sonicmoon_lv2_chain *chain, bool bypass);
bool sonicmoon_lv2_chain_bypass(const sonicmoon_lv2_chain *chain);

/* Process in place through every instance, in insertion order. */
sonicmoon_lv2_status sonicmoon_lv2_chain_run(sonicmoon_lv2_chain *chain,
                                             float *left,
                                             float *right,
                                             uint32_t frames);

#ifdef __cplusplus
}
#endif

#endif /* SONICMOON_LV2_CHAIN_H */
