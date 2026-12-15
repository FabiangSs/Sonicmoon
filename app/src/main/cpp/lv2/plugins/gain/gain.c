/*
 * Sonicmoon test LV2 plugin — stereo gain with bypass.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Purpose: verify discovery, port metadata, load, processing and unload of the
 * Sonicmoon LV2 host. It is not a production effect.
 *
 * Ports (index order must match gain.ttl):
 *   0 input_l   audio input,  left
 *   1 input_r   audio input,  right
 *   2 output_l  audio output, left
 *   3 output_r  audio output, right
 *   4 gain      control input, 0.0 .. 4.0, default 1.0
 *   5 bypass    control input, toggled, default 0.0
 */

#include <lv2/core/lv2.h>

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define SONICMOON_GAIN_URI "https://sonicmoon.dev/lv2/gain"

typedef enum SonicmoonGainPort {
  SONICMOON_GAIN_INPUT_L = 0,
  SONICMOON_GAIN_INPUT_R = 1,
  SONICMOON_GAIN_OUTPUT_L = 2,
  SONICMOON_GAIN_OUTPUT_R = 3,
  SONICMOON_GAIN_GAIN = 4,
  SONICMOON_GAIN_BYPASS = 5
} SonicmoonGainPort;

typedef struct SonicmoonGain {
  const float *input_l;
  const float *input_r;
  float *output_l;
  float *output_r;
  const float *gain;
  const float *bypass;
} SonicmoonGain;

static LV2_Handle gain_instantiate(const LV2_Descriptor *descriptor,
                                   double rate,
                                   const char *bundle_path,
                                   const LV2_Feature *const *features) {
  (void)descriptor;
  (void)rate;
  (void)bundle_path;
  (void)features;

  return (LV2_Handle)calloc(1, sizeof(SonicmoonGain));
}

static void gain_connect_port(LV2_Handle handle, uint32_t port, void *data) {
  SonicmoonGain *self = (SonicmoonGain *)handle;
  if (!self) {
    return;
  }

  switch ((SonicmoonGainPort)port) {
    case SONICMOON_GAIN_INPUT_L:
      self->input_l = (const float *)data;
      break;
    case SONICMOON_GAIN_INPUT_R:
      self->input_r = (const float *)data;
      break;
    case SONICMOON_GAIN_OUTPUT_L:
      self->output_l = (float *)data;
      break;
    case SONICMOON_GAIN_OUTPUT_R:
      self->output_r = (float *)data;
      break;
    case SONICMOON_GAIN_GAIN:
      self->gain = (const float *)data;
      break;
    case SONICMOON_GAIN_BYPASS:
      self->bypass = (const float *)data;
      break;
    default:
      break;
  }
}

static void gain_activate(LV2_Handle handle) {
  (void)handle;
}

static void gain_run(LV2_Handle handle, uint32_t sample_count) {
  SonicmoonGain *self = (SonicmoonGain *)handle;
  if (!self || !self->output_l || !self->output_r) {
    return;
  }

  if (!self->input_l || !self->input_r) {
    memset(self->output_l, 0, (size_t)sample_count * sizeof(float));
    memset(self->output_r, 0, (size_t)sample_count * sizeof(float));
    return;
  }

  const bool bypassed = (self->bypass != NULL) && (*self->bypass > 0.5f);
  const float gain = (self->gain != NULL) ? *self->gain : 1.0f;

  for (uint32_t i = 0; i < sample_count; ++i) {
    self->output_l[i] = bypassed ? self->input_l[i] : self->input_l[i] * gain;
    self->output_r[i] = bypassed ? self->input_r[i] : self->input_r[i] * gain;
  }
}

static void gain_deactivate(LV2_Handle handle) {
  (void)handle;
}

static void gain_cleanup(LV2_Handle handle) {
  free(handle);
}

static const void *gain_extension_data(const char *uri) {
  (void)uri;
  return NULL;
}

static const LV2_Descriptor gain_descriptor = {
    SONICMOON_GAIN_URI,
    gain_instantiate,
    gain_connect_port,
    gain_activate,
    gain_run,
    gain_deactivate,
    gain_cleanup,
    gain_extension_data};

LV2_SYMBOL_EXPORT
const LV2_Descriptor *lv2_descriptor(uint32_t index) {
  return (index == 0) ? &gain_descriptor : NULL;
}
