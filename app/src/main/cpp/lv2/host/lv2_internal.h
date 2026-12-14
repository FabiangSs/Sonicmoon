/*
 * Sonicmoon LV2 host — internal declarations shared by the host sources.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SONICMOON_LV2_INTERNAL_H
#define SONICMOON_LV2_INTERNAL_H

#include "lv2_host.h"

#include <lilv/lilv.h>
#include <lv2/core/lv2.h>
#include <lv2/urid/urid.h>

#include "lv2_log.h"

#define SONICMOON_LV2_URID_CAPACITY 128
#define SONICMOON_LV2_URID_URI_SIZE 256
#define SONICMOON_LV2_MAX_CONTROLS 32
#define SONICMOON_LV2_TEXT_MAX 512

typedef struct sonicmoon_lv2_urid_entry {
  char uri[SONICMOON_LV2_URID_URI_SIZE];
  LV2_URID id;
} sonicmoon_lv2_urid_entry;

typedef struct sonicmoon_lv2_urid_map {
  sonicmoon_lv2_urid_entry entries[SONICMOON_LV2_URID_CAPACITY];
  unsigned count;
  LV2_URID_Map map;
  LV2_URID_Unmap unmap;
} sonicmoon_lv2_urid_map;

typedef struct sonicmoon_lv2_feature_set {
  LV2_Feature features[2];
  LV2_Feature *array[3];
} sonicmoon_lv2_feature_set;

typedef struct sonicmoon_lv2_control {
  char symbol[SONICMOON_LV2_SYMBOL_MAX];
  float value;
  uint32_t port_index;
  bool is_output;
} sonicmoon_lv2_control;

struct sonicmoon_lv2_host {
  LilvWorld *world;
  char bundle_paths[SONICMOON_LV2_MAX_BUNDLE_PATHS][SONICMOON_LV2_BUNDLE_PATH_MAX];
  unsigned bundle_path_count;
  bool bundles_loaded;
  sonicmoon_lv2_urid_map urid_map;
  sonicmoon_lv2_plugin_info *plugins;
  unsigned plugin_count;
};

struct sonicmoon_lv2_instance {
  sonicmoon_lv2_host *host;
  LilvInstance *lilv_instance;
  const LilvPlugin *lilv_plugin;
  sonicmoon_lv2_plugin_info info;
  double sample_rate;
  uint32_t max_block_size;
  bool activated;
  bool in_place_broken;
  int input_index[2];
  int output_index[2];
  float *scratch_left;
  float *scratch_right;
  sonicmoon_lv2_control controls[SONICMOON_LV2_MAX_CONTROLS];
  unsigned control_count;
};

/* lv2_urid.c */
void sonicmoon_lv2_urid_map_init(sonicmoon_lv2_urid_map *map);
LV2_URID sonicmoon_lv2_urid_get(sonicmoon_lv2_urid_map *map, const char *uri);
const char *sonicmoon_lv2_urid_id_to_uri(const sonicmoon_lv2_urid_map *map, LV2_URID id);

/* lv2_features.c */
void sonicmoon_lv2_features_init(sonicmoon_lv2_feature_set *set,
                                 sonicmoon_lv2_urid_map *urid_map);

/* lv2_ports.c */
sonicmoon_lv2_status sonicmoon_lv2_collect_ports(sonicmoon_lv2_host *host,
                                                 const LilvPlugin *plugin,
                                                 sonicmoon_lv2_plugin_info *info);

/* lv2_host.c (internal helpers used by lv2_instance.c) */
void sonicmoon_lv2_copy_text(char *destination, size_t size, const char *source);
const LilvPlugin *sonicmoon_lv2_find_lilv_plugin(sonicmoon_lv2_host *host,
                                                 const char *plugin_uri);
void sonicmoon_lv2_write_error(char *buffer, size_t size, const char *message);

#endif /* SONICMOON_LV2_INTERNAL_H */
