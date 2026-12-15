/*
 * Sonicmoon LV2 runtime — buffer allocation helpers.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "lv2_buffers.h"

#include <stdlib.h>
#include <string.h>

sonicmoon_lv2_status sonicmoon_lv2_buffers_init(sonicmoon_lv2_buffers *buffers,
                                                uint32_t capacity) {
  if (!buffers || capacity == 0) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  buffers->left = calloc(capacity, sizeof(float));
  buffers->right = calloc(capacity, sizeof(float));
  buffers->capacity = capacity;

  if (!buffers->left || !buffers->right) {
    sonicmoon_lv2_buffers_free(buffers);
    return SONICMOON_LV2_ERR_MEMORY;
  }

  return SONICMOON_LV2_OK;
}

void sonicmoon_lv2_buffers_free(sonicmoon_lv2_buffers *buffers) {
  if (!buffers) {
    return;
  }

  free(buffers->left);
  free(buffers->right);
  buffers->left = NULL;
  buffers->right = NULL;
  buffers->capacity = 0;
}

void sonicmoon_lv2_buffers_clear(sonicmoon_lv2_buffers *buffers) {
  if (!buffers || !buffers->left || !buffers->right) {
    return;
  }

  memset(buffers->left, 0, (size_t)buffers->capacity * sizeof(float));
  memset(buffers->right, 0, (size_t)buffers->capacity * sizeof(float));
}
