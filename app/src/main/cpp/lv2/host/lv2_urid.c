/*
 * Sonicmoon LV2 host — URID map/unmap feature.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Fixed capacity, no allocation. Control thread only: plugins ask for URIDs
 * while the host is setting them up, never from the audio callback (the LV2
 * urid:map feature is only guaranteed to be callable outside run()).
 */

#include "lv2_internal.h"

#include <string.h>

static LV2_URID map_uri(LV2_URID_Map_Handle handle, const char *uri) {
  return sonicmoon_lv2_urid_get((sonicmoon_lv2_urid_map *)handle, uri);
}

static const char *unmap_uri(LV2_URID_Unmap_Handle handle, LV2_URID urid) {
  return sonicmoon_lv2_urid_id_to_uri((const sonicmoon_lv2_urid_map *)handle, urid);
}

void sonicmoon_lv2_urid_map_init(sonicmoon_lv2_urid_map *map) {
  if (!map) {
    return;
  }

  memset(map, 0, sizeof(*map));

  map->map.handle = map;
  map->map.map = map_uri;
  map->unmap.handle = map;
  map->unmap.unmap = unmap_uri;
}

LV2_URID sonicmoon_lv2_urid_get(sonicmoon_lv2_urid_map *map, const char *uri) {
  if (!map || !uri || uri[0] == '\0') {
    return 0;
  }

  const size_t length = strlen(uri);
  if (length >= SONICMOON_LV2_URID_URI_SIZE) {
    return 0;
  }

  for (unsigned i = 0; i < map->count; ++i) {
    if (strcmp(map->entries[i].uri, uri) == 0) {
      return map->entries[i].id;
    }
  }

  if (map->count >= SONICMOON_LV2_URID_CAPACITY) {
    return 0;
  }

  sonicmoon_lv2_urid_entry *entry = &map->entries[map->count];
  memcpy(entry->uri, uri, length + 1);
  entry->id = map->count + 1;
  map->count += 1;

  return entry->id;
}

const char *sonicmoon_lv2_urid_id_to_uri(const sonicmoon_lv2_urid_map *map, LV2_URID id) {
  if (!map || id == 0) {
    return NULL;
  }

  for (unsigned i = 0; i < map->count; ++i) {
    if (map->entries[i].id == id) {
      return map->entries[i].uri;
    }
  }

  return NULL;
}
