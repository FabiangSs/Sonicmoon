/*
 * Sonicmoon LV2 host — LV2 feature list passed to plugin instantiate().
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Only the two features that a minimal stereo effect host must provide:
 *   - urid:map                (URIDs for atom/event parameters)
 *   - buf-size:boundedBlockLength (the host guarantees a maximum block size)
 *
 * Deliberately absent at this stage: options, worker, state, log.
 * Plugins that require them are rejected by lilv (instantiate returns NULL).
 */

#include "lv2_internal.h"

#include <lv2/buf-size/buf-size.h>

void sonicmoon_lv2_features_init(sonicmoon_lv2_feature_set *set,
                                 sonicmoon_lv2_urid_map *urid_map) {
  if (!set) {
    return;
  }

  set->features[0].URI = LV2_URID__map;
  set->features[0].data = urid_map ? &urid_map->map : NULL;
  set->features[1].URI = LV2_BUF_SIZE__boundedBlockLength;
  set->features[1].data = NULL;

  set->array[0] = &set->features[0];
  set->array[1] = &set->features[1];
  set->array[2] = NULL;
}
