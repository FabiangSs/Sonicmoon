/*
 * Sonicmoon LV2 runtime — chain implementation.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "lv2_chain.h"

#include <stdatomic.h>
#include <stdlib.h>

struct sonicmoon_lv2_chain {
  sonicmoon_lv2_instance *instances[SONICMOON_LV2_CHAIN_MAX_INSTANCES];
  _Atomic unsigned count;
  atomic_bool bypass;
  uint32_t max_block_size;
};

sonicmoon_lv2_chain *sonicmoon_lv2_chain_new(uint32_t max_block_size) {
  if (max_block_size == 0) {
    return NULL;
  }

  sonicmoon_lv2_chain *chain = calloc(1, sizeof(*chain));
  if (!chain) {
    return NULL;
  }

  chain->max_block_size = max_block_size;
  atomic_init(&chain->count, 0u);
  atomic_init(&chain->bypass, false);

  return chain;
}

void sonicmoon_lv2_chain_free(sonicmoon_lv2_chain *chain) {
  free(chain);
}

sonicmoon_lv2_status sonicmoon_lv2_chain_add(sonicmoon_lv2_chain *chain,
                                             sonicmoon_lv2_instance *instance) {
  if (!chain || !instance) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  const unsigned count = atomic_load_explicit(&chain->count, memory_order_acquire);
  if (count >= SONICMOON_LV2_CHAIN_MAX_INSTANCES) {
    return SONICMOON_LV2_ERR_LIMIT;
  }

  chain->instances[count] = instance;

  /* Release: the audio thread only sees the new instance after its pointer is set. */
  atomic_store_explicit(&chain->count, count + 1, memory_order_release);

  return SONICMOON_LV2_OK;
}

sonicmoon_lv2_status sonicmoon_lv2_chain_remove_all(sonicmoon_lv2_chain *chain) {
  if (!chain) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  atomic_store_explicit(&chain->count, 0u, memory_order_release);

  for (unsigned i = 0; i < SONICMOON_LV2_CHAIN_MAX_INSTANCES; ++i) {
    chain->instances[i] = NULL;
  }

  return SONICMOON_LV2_OK;
}

unsigned sonicmoon_lv2_chain_count(const sonicmoon_lv2_chain *chain) {
  if (!chain) {
    return 0;
  }
  return atomic_load_explicit(&chain->count, memory_order_acquire);
}

void sonicmoon_lv2_chain_set_bypass(sonicmoon_lv2_chain *chain, bool bypass) {
  if (!chain) {
    return;
  }
  atomic_store_explicit(&chain->bypass, bypass, memory_order_relaxed);
}

bool sonicmoon_lv2_chain_bypass(const sonicmoon_lv2_chain *chain) {
  if (!chain) {
    return true;
  }
  return atomic_load_explicit(&chain->bypass, memory_order_relaxed);
}

sonicmoon_lv2_status sonicmoon_lv2_chain_run(sonicmoon_lv2_chain *chain,
                                             float *left,
                                             float *right,
                                             uint32_t frames) {
  if (!chain || !left || !right) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  if (frames > chain->max_block_size) {
    return SONICMOON_LV2_ERR_BLOCK_SIZE;
  }

  if (frames == 0) {
    return SONICMOON_LV2_OK;
  }

  if (atomic_load_explicit(&chain->bypass, memory_order_relaxed)) {
    return SONICMOON_LV2_OK;
  }

  const unsigned count = atomic_load_explicit(&chain->count, memory_order_acquire);

  for (unsigned i = 0; i < count; ++i) {
    sonicmoon_lv2_instance *instance = chain->instances[i];
    if (!instance) {
      continue;
    }

    const sonicmoon_lv2_status status = sonicmoon_lv2_instance_run(instance, left, right, frames);
    if (status != SONICMOON_LV2_OK) {
      return status;
    }
  }

  return SONICMOON_LV2_OK;
}
