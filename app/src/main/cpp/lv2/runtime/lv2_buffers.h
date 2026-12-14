/*
 * Sonicmoon LV2 runtime — preallocated interleaved-free stereo buffers.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The host processes two separate float arrays (left and right), which is the
 * same layout that jdspController.c already uses in tmpBuffer[0]/tmpBuffer[1].
 * Buffers are allocated once, outside the audio callback.
 */

#ifndef SONICMOON_LV2_BUFFERS_H
#define SONICMOON_LV2_BUFFERS_H

#include "lv2_host.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sonicmoon_lv2_buffers {
  float *left;
  float *right;
  uint32_t capacity;
} sonicmoon_lv2_buffers;

sonicmoon_lv2_status sonicmoon_lv2_buffers_init(sonicmoon_lv2_buffers *buffers,
                                                uint32_t capacity);
void sonicmoon_lv2_buffers_free(sonicmoon_lv2_buffers *buffers);
void sonicmoon_lv2_buffers_clear(sonicmoon_lv2_buffers *buffers);

#ifdef __cplusplus
}
#endif

#endif /* SONICMOON_LV2_BUFFERS_H */
