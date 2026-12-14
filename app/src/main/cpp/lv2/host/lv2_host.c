/*
 * Sonicmoon LV2 host — world, bundle paths and plugin discovery.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Only private bundle directories are scanned. LV2_PATH is never used, so the
 * host cannot pick up random files from the filesystem of the device.
 */

#include "lv2_internal.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SONICMOON_LV2_CORE_IN_PLACE_BROKEN "http://lv2plug.in/ns/lv2core#inPlaceBroken"

void sonicmoon_lv2_copy_text(char *destination, size_t size, const char *source) {
  if (!destination || size == 0) {
    return;
  }

  if (!source) {
    destination[0] = '\0';
    return;
  }

  size_t length = strlen(source);
  if (length >= size) {
    length = size - 1;
  }

  memcpy(destination, source, length);
  destination[length] = '\0';
}

void sonicmoon_lv2_write_error(char *buffer, size_t size, const char *message) {
  sonicmoon_lv2_copy_text(buffer, size, message);
}

const char *sonicmoon_lv2_status_string(sonicmoon_lv2_status status) {
  switch (status) {
    case SONICMOON_LV2_OK:
      return "ok";
    case SONICMOON_LV2_ERR_ARGUMENT:
      return "invalid argument";
    case SONICMOON_LV2_ERR_MEMORY:
      return "out of memory";
    case SONICMOON_LV2_ERR_WORLD:
      return "lilv world or bundle loading failed";
    case SONICMOON_LV2_ERR_NOT_FOUND:
      return "not found";
    case SONICMOON_LV2_ERR_LIMIT:
      return "limit reached";
    case SONICMOON_LV2_ERR_INSTANTIATE:
      return "plugin instantiate failed";
    case SONICMOON_LV2_ERR_UNSUPPORTED:
      return "plugin does not fit the supported profile";
    case SONICMOON_LV2_ERR_STATE:
      return "invalid instance state";
    case SONICMOON_LV2_ERR_BLOCK_SIZE:
      return "block larger than the negotiated maximum";
    default:
      return "unknown status";
  }
}

sonicmoon_lv2_host *sonicmoon_lv2_host_new(void) {
  sonicmoon_lv2_host *host = calloc(1, sizeof(*host));
  if (!host) {
    return NULL;
  }

  host->world = lilv_world_new();
  if (!host->world) {
    free(host);
    return NULL;
  }

  sonicmoon_lv2_urid_map_init(&host->urid_map);

  return host;
}

void sonicmoon_lv2_host_free(sonicmoon_lv2_host *host) {
  if (!host) {
    return;
  }

  free(host->plugins);
  host->plugins = NULL;
  host->plugin_count = 0;

  if (host->world) {
    lilv_world_free(host->world);
    host->world = NULL;
  }

  free(host);
}

sonicmoon_lv2_status sonicmoon_lv2_host_add_bundle_path(sonicmoon_lv2_host *host,
                                                        const char *path) {
  if (!host || !path || path[0] == '\0') {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  if (host->bundle_path_count >= SONICMOON_LV2_MAX_BUNDLE_PATHS) {
    return SONICMOON_LV2_ERR_LIMIT;
  }

  const size_t length = strlen(path);
  if (length >= SONICMOON_LV2_BUNDLE_PATH_MAX) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  sonicmoon_lv2_copy_text(host->bundle_paths[host->bundle_path_count],
                          SONICMOON_LV2_BUNDLE_PATH_MAX, path);
  host->bundle_path_count += 1;
  host->bundles_loaded = false;

  return SONICMOON_LV2_OK;
}

unsigned sonicmoon_lv2_host_bundle_path_count(const sonicmoon_lv2_host *host) {
  return host ? host->bundle_path_count : 0;
}

static bool is_directory(const char *path) {
  struct stat info;
  if (stat(path, &info) != 0) {
    return false;
  }
  return S_ISDIR(info.st_mode);
}

static sonicmoon_lv2_status load_bundles(sonicmoon_lv2_host *host) {
  bool loaded_any = false;

  for (unsigned i = 0; i < host->bundle_path_count; ++i) {
    const char *path = host->bundle_paths[i];

    if (!is_directory(path)) {
      sonicmoon_lv2_logw("bundle path is not a directory: %s", path);
      continue;
    }

    /* lilv reads manifest.ttl and resolves rdfs:seeAlso against the bundle
     * URI. Without the trailing slash the URI names a file, so <gain.ttl>
     * resolves to the parent directory and the port metadata is lost. */
    char bundle_dir[SONICMOON_LV2_BUNDLE_PATH_MAX + 2];
    size_t dir_length = strlen(path);
    if (dir_length > SONICMOON_LV2_BUNDLE_PATH_MAX) {
      dir_length = SONICMOON_LV2_BUNDLE_PATH_MAX;
    }
    memcpy(bundle_dir, path, dir_length);
    if (dir_length == 0 || bundle_dir[dir_length - 1] != '/') {
      bundle_dir[dir_length++] = '/';
    }
    bundle_dir[dir_length] = '\0';

    LilvNode *bundle_uri = lilv_new_file_uri(host->world, NULL, bundle_dir);
    if (!bundle_uri) {
      sonicmoon_lv2_loge("cannot build a file URI for %s", path);
      return SONICMOON_LV2_ERR_WORLD;
    }

    lilv_world_load_bundle(host->world, bundle_uri);
    lilv_node_free(bundle_uri);
    loaded_any = true;
  }

  if (!loaded_any) {
    return SONICMOON_LV2_ERR_WORLD;
  }

  /* Optional: without the LV2 .ttl files these do nothing harmful. They only
   * improve class labels and instance/plugin feature checks. */
  lilv_world_load_specifications(host->world);
  lilv_world_load_plugin_classes(host->world);

  host->bundles_loaded = true;
  return SONICMOON_LV2_OK;
}

static void free_plugin_list(sonicmoon_lv2_host *host) {
  free(host->plugins);
  host->plugins = NULL;
  host->plugin_count = 0;
}

sonicmoon_lv2_status sonicmoon_lv2_host_scan(sonicmoon_lv2_host *host) {
  if (!host) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  if (!host->bundles_loaded) {
    const sonicmoon_lv2_status status = load_bundles(host);
    if (status != SONICMOON_LV2_OK) {
      return status;
    }
  }

  free_plugin_list(host);

  host->plugins = calloc(SONICMOON_LV2_MAX_PLUGINS, sizeof(*host->plugins));
  if (!host->plugins) {
    return SONICMOON_LV2_ERR_MEMORY;
  }

  const LilvPlugins *all_plugins = lilv_world_get_all_plugins(host->world);
  if (!all_plugins) {
    return SONICMOON_LV2_ERR_WORLD;
  }

  LILV_FOREACH(plugins, iterator, all_plugins) {
    if (host->plugin_count >= SONICMOON_LV2_MAX_PLUGINS) {
      sonicmoon_lv2_logw("more than %d plugins found; the rest is ignored",
                         SONICMOON_LV2_MAX_PLUGINS);
      break;
    }

    const LilvPlugin *plugin = lilv_plugins_get(all_plugins, iterator);
    if (!plugin) {
      continue;
    }

    const LilvNode *uri_node = lilv_plugin_get_uri(plugin);
    if (!uri_node) {
      continue;
    }

    const char *uri = lilv_node_as_uri(uri_node);
    if (!uri || strlen(uri) >= SONICMOON_LV2_URI_MAX) {
      sonicmoon_lv2_logw("skipping a plugin with an unusable URI");
      continue;
    }

    sonicmoon_lv2_plugin_info *info = &host->plugins[host->plugin_count];
    sonicmoon_lv2_copy_text(info->uri, sizeof(info->uri), uri);

    LilvNode *name = lilv_plugin_get_name(plugin);
    if (name) {
      sonicmoon_lv2_copy_text(info->name, sizeof(info->name), lilv_node_as_string(name));
      lilv_node_free(name);
    }
    if (info->name[0] == '\0') {
      sonicmoon_lv2_copy_text(info->name, sizeof(info->name), uri);
    }

    LilvNode *author = lilv_plugin_get_author_name(plugin);
    if (author) {
      sonicmoon_lv2_copy_text(info->author, sizeof(info->author),
                              lilv_node_as_string(author));
      lilv_node_free(author);
    }

    const LilvNode *bundle_uri = lilv_plugin_get_bundle_uri(plugin);
    if (bundle_uri) {
      const char *bundle_uri_text = lilv_node_as_uri(bundle_uri);
      if (bundle_uri_text) {
        char *bundle_path = lilv_file_uri_parse(bundle_uri_text, NULL);
        if (bundle_path) {
          sonicmoon_lv2_copy_text(info->bundle_path, sizeof(info->bundle_path),
                                  bundle_path);
          lilv_free(bundle_path);
        }
      }
    }

    const sonicmoon_lv2_status ports_status =
        sonicmoon_lv2_collect_ports(host, plugin, info);
    if (ports_status != SONICMOON_LV2_OK) {
      sonicmoon_lv2_logw("cannot read the ports of %s", info->uri);
      continue;
    }

    host->plugin_count += 1;
  }

  sonicmoon_lv2_logi("scan finished: %u plugin(s) in %u bundle path(s)",
                     host->plugin_count, host->bundle_path_count);

  return SONICMOON_LV2_OK;
}

unsigned sonicmoon_lv2_host_plugin_count(const sonicmoon_lv2_host *host) {
  return host ? host->plugin_count : 0;
}

const sonicmoon_lv2_plugin_info *sonicmoon_lv2_host_plugin_at(const sonicmoon_lv2_host *host,
                                                             unsigned index) {
  if (!host || index >= host->plugin_count) {
    return NULL;
  }
  return &host->plugins[index];
}

const sonicmoon_lv2_plugin_info *sonicmoon_lv2_host_find_plugin(const sonicmoon_lv2_host *host,
                                                               const char *plugin_uri) {
  if (!host || !plugin_uri || !host->plugins) {
    return NULL;
  }

  for (unsigned i = 0; i < host->plugin_count; ++i) {
    if (strcmp(host->plugins[i].uri, plugin_uri) == 0) {
      return &host->plugins[i];
    }
  }

  return NULL;
}

const LilvPlugin *sonicmoon_lv2_find_lilv_plugin(sonicmoon_lv2_host *host,
                                                 const char *plugin_uri) {
  if (!host || !plugin_uri || !host->world) {
    return NULL;
  }

  LilvNode *uri = lilv_new_uri(host->world, plugin_uri);
  if (!uri) {
    return NULL;
  }

  const LilvPlugin *plugin = lilv_plugins_get_by_uri(lilv_world_get_all_plugins(host->world),
                                                    uri);
  lilv_node_free(uri);

  return plugin;
}

bool sonicmoon_lv2_plugin_is_in_place_broken(sonicmoon_lv2_host *host,
                                             const LilvPlugin *plugin) {
  if (!host || !plugin) {
    return false;
  }

  LilvNode *node = lilv_new_uri(host->world, SONICMOON_LV2_CORE_IN_PLACE_BROKEN);
  if (!node) {
    return false;
  }

  const bool broken = lilv_plugin_has_feature(plugin, node);
  lilv_node_free(node);

  return broken;
}
