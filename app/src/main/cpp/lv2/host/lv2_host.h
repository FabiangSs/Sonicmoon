/*
 * Sonicmoon LV2 host — public C API.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The host is optionally connected to the Rootless ARM64 JamesDSP processing chain.
 * The Android app enables it only when the pinned LV2 dependency prefix is passed
 * to CMake. Root/enhanced and non-ARM64 builds keep the original audio path.
 *
 * Thread model:
 *   - host_new/free, add_bundle_path, scan, instantiate and instance_free do file
 *     I/O, allocation and dlopen. Call them from a control thread only.
 *   - instance_run and instance_set_control are realtime-safe operations.
 *     Sonicmoon's bridge applies UI parameter changes at an audio-block boundary.
 *     Plugin discovery, instantiation, activation and destruction stay off audio.
 */

#ifndef SONICMOON_LV2_HOST_H
#define SONICMOON_LV2_HOST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SONICMOON_LV2_URI_MAX 256
#define SONICMOON_LV2_NAME_MAX 128
#define SONICMOON_LV2_SYMBOL_MAX 64
#define SONICMOON_LV2_BUNDLE_PATH_MAX 512
#define SONICMOON_LV2_MAX_BUNDLE_PATHS 8
#define SONICMOON_LV2_MAX_PLUGINS 64
#define SONICMOON_LV2_MAX_PORTS 32

typedef enum sonicmoon_lv2_status {
  SONICMOON_LV2_OK = 0,
  SONICMOON_LV2_ERR_ARGUMENT = -1,
  SONICMOON_LV2_ERR_MEMORY = -2,
  SONICMOON_LV2_ERR_WORLD = -3,
  SONICMOON_LV2_ERR_NOT_FOUND = -4,
  SONICMOON_LV2_ERR_LIMIT = -5,
  SONICMOON_LV2_ERR_INSTANTIATE = -6,
  SONICMOON_LV2_ERR_UNSUPPORTED = -7,
  SONICMOON_LV2_ERR_STATE = -8,
  SONICMOON_LV2_ERR_BLOCK_SIZE = -9
} sonicmoon_lv2_status;

typedef enum sonicmoon_lv2_port_kind {
  SONICMOON_LV2_PORT_UNKNOWN = 0,
  SONICMOON_LV2_PORT_AUDIO_INPUT,
  SONICMOON_LV2_PORT_AUDIO_OUTPUT,
  SONICMOON_LV2_PORT_CONTROL_INPUT,
  SONICMOON_LV2_PORT_CONTROL_OUTPUT
} sonicmoon_lv2_port_kind;

typedef struct sonicmoon_lv2_port_info {
  uint32_t index;
  char symbol[SONICMOON_LV2_SYMBOL_MAX];
  char name[SONICMOON_LV2_NAME_MAX];
  sonicmoon_lv2_port_kind kind;
  float minimum;
  float maximum;
  float default_value;
  bool is_integer;
  bool is_toggled;
} sonicmoon_lv2_port_info;

typedef struct sonicmoon_lv2_plugin_info {
  char uri[SONICMOON_LV2_URI_MAX];
  char name[SONICMOON_LV2_NAME_MAX];
  char author[SONICMOON_LV2_NAME_MAX];
  char bundle_path[SONICMOON_LV2_BUNDLE_PATH_MAX];
  uint32_t port_count;
  sonicmoon_lv2_port_info ports[SONICMOON_LV2_MAX_PORTS];
  uint32_t audio_input_count;
  uint32_t audio_output_count;
  bool is_stereo_effect;
} sonicmoon_lv2_plugin_info;

typedef struct sonicmoon_lv2_host sonicmoon_lv2_host;
typedef struct sonicmoon_lv2_instance sonicmoon_lv2_instance;

/* Human-readable text for a status code. Never returns NULL. */
const char *sonicmoon_lv2_status_string(sonicmoon_lv2_status status);

/* ------------------------------------------------------------------ */
/* Host and discovery                                                  */
/* ------------------------------------------------------------------ */

sonicmoon_lv2_host *sonicmoon_lv2_host_new(void);
void sonicmoon_lv2_host_free(sonicmoon_lv2_host *host);

/* Add a private bundle directory (for example app filesDir/lv2). The directory
 * must exist on the real filesystem: lilv opens manifest.ttl and the plugin
 * binary with open()/dlopen(). */
sonicmoon_lv2_status sonicmoon_lv2_host_add_bundle_path(sonicmoon_lv2_host *host,
                                                        const char *path);
unsigned sonicmoon_lv2_host_bundle_path_count(const sonicmoon_lv2_host *host);

/* Load the added bundles and read the plugin list. Safe to call again; the list
 * is rebuilt. Control thread only. */
sonicmoon_lv2_status sonicmoon_lv2_host_scan(sonicmoon_lv2_host *host);

unsigned sonicmoon_lv2_host_plugin_count(const sonicmoon_lv2_host *host);
const sonicmoon_lv2_plugin_info *sonicmoon_lv2_host_plugin_at(const sonicmoon_lv2_host *host,
                                                             unsigned index);
const sonicmoon_lv2_plugin_info *sonicmoon_lv2_host_find_plugin(const sonicmoon_lv2_host *host,
                                                               const char *plugin_uri);

/* ------------------------------------------------------------------ */
/* Instances                                                           */
/* ------------------------------------------------------------------ */

/* Instantiate a stereo effect. Fails with SONICMOON_LV2_ERR_UNSUPPORTED when the
 * plugin does not have exactly two audio inputs and two audio outputs.
 * On failure *out_instance stays NULL and error_buffer (if any) gets a message. */
sonicmoon_lv2_status sonicmoon_lv2_host_instantiate(sonicmoon_lv2_host *host,
                                                    const char *plugin_uri,
                                                    double sample_rate,
                                                    uint32_t max_block_size,
                                                    sonicmoon_lv2_instance **out_instance,
                                                    char *error_buffer,
                                                    size_t error_size);

sonicmoon_lv2_status sonicmoon_lv2_instance_activate(sonicmoon_lv2_instance *instance);
sonicmoon_lv2_status sonicmoon_lv2_instance_deactivate(sonicmoon_lv2_instance *instance);
void sonicmoon_lv2_instance_free(sonicmoon_lv2_instance *instance);

/* Process in place. left/right hold exactly `frames` samples each.
 * Realtime safe. Call only between activate and deactivate. */
sonicmoon_lv2_status sonicmoon_lv2_instance_run(sonicmoon_lv2_instance *instance,
                                                float *left,
                                                float *right,
                                                uint32_t frames);

/* Control access by port symbol. Realtime safe for input controls.
 * Returns SONICMOON_LV2_ERR_NOT_FOUND for an unknown or output-only symbol. */
sonicmoon_lv2_status sonicmoon_lv2_instance_set_control(sonicmoon_lv2_instance *instance,
                                                        const char *symbol,
                                                        float value);
sonicmoon_lv2_status sonicmoon_lv2_instance_get_control(const sonicmoon_lv2_instance *instance,
                                                        const char *symbol,
                                                        float *out_value);

const sonicmoon_lv2_plugin_info *sonicmoon_lv2_instance_info(const sonicmoon_lv2_instance *instance);
bool sonicmoon_lv2_instance_in_place_broken(const sonicmoon_lv2_instance *instance);
double sonicmoon_lv2_instance_sample_rate(const sonicmoon_lv2_instance *instance);
uint32_t sonicmoon_lv2_instance_max_block_size(const sonicmoon_lv2_instance *instance);

#ifdef __cplusplus
}
#endif

#endif /* SONICMOON_LV2_HOST_H */
