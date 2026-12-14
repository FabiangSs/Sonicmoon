/*
 * Sonicmoon LV2 host — plugin instance lifecycle and processing.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "lv2_internal.h"

#include <stdlib.h>
#include <string.h>

bool sonicmoon_lv2_plugin_is_in_place_broken(sonicmoon_lv2_host *host,
                                             const LilvPlugin *plugin);

static sonicmoon_lv2_status connect_control_ports(sonicmoon_lv2_instance *instance) {
  for (unsigned i = 0; i < instance->info.port_count; ++i) {
    const sonicmoon_lv2_port_info *port = &instance->info.ports[i];

    if (port->kind != SONICMOON_LV2_PORT_CONTROL_INPUT &&
        port->kind != SONICMOON_LV2_PORT_CONTROL_OUTPUT) {
      continue;
    }

    if (instance->control_count >= SONICMOON_LV2_MAX_CONTROLS) {
      sonicmoon_lv2_logw("plugin has more than %d control ports; extra controls are ignored",
                         SONICMOON_LV2_MAX_CONTROLS);
      break;
    }

    sonicmoon_lv2_control *control = &instance->controls[instance->control_count];
    memset(control, 0, sizeof(*control));
    sonicmoon_lv2_copy_text(control->symbol, sizeof(control->symbol), port->symbol);
    control->value = port->default_value;
    control->port_index = port->index;
    control->is_output = (port->kind == SONICMOON_LV2_PORT_CONTROL_OUTPUT);

    lilv_instance_connect_port(instance->lilv_instance, port->index, &control->value);
    instance->control_count += 1;
  }

  return SONICMOON_LV2_OK;
}

sonicmoon_lv2_status sonicmoon_lv2_host_instantiate(sonicmoon_lv2_host *host,
                                                    const char *plugin_uri,
                                                    double sample_rate,
                                                    uint32_t max_block_size,
                                                    sonicmoon_lv2_instance **out_instance,
                                                    char *error_buffer,
                                                    size_t error_size) {
  if (error_buffer && error_size > 0) {
    error_buffer[0] = '\0';
  }

  if (!host || !plugin_uri || !out_instance) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  *out_instance = NULL;

  if (!(sample_rate > 0.0) || max_block_size == 0) {
    sonicmoon_lv2_write_error(error_buffer, error_size,
                              "sample rate and maximum block size must be positive");
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  if (!host->plugins) {
    const sonicmoon_lv2_status scan_status = sonicmoon_lv2_host_scan(host);
    if (scan_status != SONICMOON_LV2_OK) {
      sonicmoon_lv2_write_error(error_buffer, error_size, "plugin scan failed");
      return scan_status;
    }
  }

  const sonicmoon_lv2_plugin_info *info = sonicmoon_lv2_host_find_plugin(host, plugin_uri);
  if (!info) {
    sonicmoon_lv2_write_error(error_buffer, error_size, "plugin URI not found in the bundles");
    return SONICMOON_LV2_ERR_NOT_FOUND;
  }

  if (!info->is_stereo_effect) {
    sonicmoon_lv2_write_error(error_buffer, error_size,
                              "only plugins with two audio inputs and two audio outputs "
                              "are supported");
    return SONICMOON_LV2_ERR_UNSUPPORTED;
  }

  const LilvPlugin *plugin = sonicmoon_lv2_find_lilv_plugin(host, plugin_uri);
  if (!plugin) {
    sonicmoon_lv2_write_error(error_buffer, error_size, "lilv cannot resolve the plugin URI");
    return SONICMOON_LV2_ERR_NOT_FOUND;
  }

  sonicmoon_lv2_instance *instance = calloc(1, sizeof(*instance));
  if (!instance) {
    sonicmoon_lv2_write_error(error_buffer, error_size, "out of memory");
    return SONICMOON_LV2_ERR_MEMORY;
  }

  instance->host = host;
  instance->lilv_plugin = plugin;
  instance->sample_rate = sample_rate;
  instance->max_block_size = max_block_size;
  instance->input_index[0] = -1;
  instance->input_index[1] = -1;
  instance->output_index[0] = -1;
  instance->output_index[1] = -1;
  instance->info = *info;

  int inputs = 0;
  int outputs = 0;
  for (unsigned i = 0; i < instance->info.port_count; ++i) {
    const sonicmoon_lv2_port_info *port = &instance->info.ports[i];
    if (port->kind == SONICMOON_LV2_PORT_AUDIO_INPUT && inputs < 2) {
      instance->input_index[inputs] = (int)port->index;
      inputs += 1;
    } else if (port->kind == SONICMOON_LV2_PORT_AUDIO_OUTPUT && outputs < 2) {
      instance->output_index[outputs] = (int)port->index;
      outputs += 1;
    }
  }

  sonicmoon_lv2_feature_set features;
  sonicmoon_lv2_features_init(&features, &host->urid_map);

  instance->lilv_instance =
      lilv_plugin_instantiate(plugin, sample_rate, (const LV2_Feature *const *)features.array);

  if (!instance->lilv_instance) {
    sonicmoon_lv2_write_error(error_buffer, error_size,
                              "the plugin could not be instantiated (missing feature?)");
    free(instance);
    return SONICMOON_LV2_ERR_INSTANTIATE;
  }

  connect_control_ports(instance);

  instance->in_place_broken = sonicmoon_lv2_plugin_is_in_place_broken(host, plugin);
  if (instance->in_place_broken) {
    instance->scratch_left = calloc(max_block_size, sizeof(float));
    instance->scratch_right = calloc(max_block_size, sizeof(float));
    if (!instance->scratch_left || !instance->scratch_right) {
      sonicmoon_lv2_instance_free(instance);
      sonicmoon_lv2_write_error(error_buffer, error_size, "out of memory for scratch buffers");
      return SONICMOON_LV2_ERR_MEMORY;
    }
  }

  sonicmoon_lv2_logi("instantiated %s at %.0f Hz, max block %u frames",
                     instance->info.name, sample_rate, max_block_size);

  *out_instance = instance;
  return SONICMOON_LV2_OK;
}

sonicmoon_lv2_status sonicmoon_lv2_instance_activate(sonicmoon_lv2_instance *instance) {
  if (!instance || !instance->lilv_instance) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  if (instance->activated) {
    return SONICMOON_LV2_OK;
  }

  lilv_instance_activate(instance->lilv_instance);
  instance->activated = true;

  return SONICMOON_LV2_OK;
}

sonicmoon_lv2_status sonicmoon_lv2_instance_deactivate(sonicmoon_lv2_instance *instance) {
  if (!instance || !instance->lilv_instance) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  if (!instance->activated) {
    return SONICMOON_LV2_OK;
  }

  lilv_instance_deactivate(instance->lilv_instance);
  instance->activated = false;

  return SONICMOON_LV2_OK;
}

void sonicmoon_lv2_instance_free(sonicmoon_lv2_instance *instance) {
  if (!instance) {
    return;
  }

  if (instance->lilv_instance) {
    if (instance->activated) {
      lilv_instance_deactivate(instance->lilv_instance);
      instance->activated = false;
    }
    lilv_instance_free(instance->lilv_instance);
    instance->lilv_instance = NULL;
  }

  free(instance->scratch_left);
  free(instance->scratch_right);
  free(instance);
}

sonicmoon_lv2_status sonicmoon_lv2_instance_run(sonicmoon_lv2_instance *instance,
                                                float *left,
                                                float *right,
                                                uint32_t frames) {
  if (!instance || !instance->lilv_instance || !left || !right) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  if (!instance->activated) {
    return SONICMOON_LV2_ERR_STATE;
  }

  if (frames > instance->max_block_size) {
    return SONICMOON_LV2_ERR_BLOCK_SIZE;
  }

  if (frames == 0) {
    return SONICMOON_LV2_OK;
  }

  float *output_left = left;
  float *output_right = right;

  if (instance->in_place_broken) {
    if (!instance->scratch_left || !instance->scratch_right) {
      return SONICMOON_LV2_ERR_MEMORY;
    }
    output_left = instance->scratch_left;
    output_right = instance->scratch_right;
  }

  /* Port pointers are reconnected per block: this is a pointer store and is
   * allowed by the LV2 specification between run() calls. */
  lilv_instance_connect_port(instance->lilv_instance,
                             (uint32_t)instance->input_index[0], left);
  lilv_instance_connect_port(instance->lilv_instance,
                             (uint32_t)instance->input_index[1], right);
  lilv_instance_connect_port(instance->lilv_instance,
                             (uint32_t)instance->output_index[0], output_left);
  lilv_instance_connect_port(instance->lilv_instance,
                             (uint32_t)instance->output_index[1], output_right);

  lilv_instance_run(instance->lilv_instance, frames);

  if (instance->in_place_broken) {
    memcpy(left, output_left, (size_t)frames * sizeof(float));
    memcpy(right, output_right, (size_t)frames * sizeof(float));
  }

  return SONICMOON_LV2_OK;
}

sonicmoon_lv2_status sonicmoon_lv2_instance_set_control(sonicmoon_lv2_instance *instance,
                                                        const char *symbol,
                                                        float value) {
  if (!instance || !symbol) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  for (unsigned i = 0; i < instance->control_count; ++i) {
    sonicmoon_lv2_control *control = &instance->controls[i];
    if (strcmp(control->symbol, symbol) == 0) {
      if (control->is_output) {
        return SONICMOON_LV2_ERR_NOT_FOUND;
      }
      control->value = value;
      return SONICMOON_LV2_OK;
    }
  }

  return SONICMOON_LV2_ERR_NOT_FOUND;
}

sonicmoon_lv2_status sonicmoon_lv2_instance_get_control(const sonicmoon_lv2_instance *instance,
                                                        const char *symbol,
                                                        float *out_value) {
  if (!instance || !symbol || !out_value) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  for (unsigned i = 0; i < instance->control_count; ++i) {
    const sonicmoon_lv2_control *control = &instance->controls[i];
    if (strcmp(control->symbol, symbol) == 0) {
      *out_value = control->value;
      return SONICMOON_LV2_OK;
    }
  }

  return SONICMOON_LV2_ERR_NOT_FOUND;
}

const sonicmoon_lv2_plugin_info *sonicmoon_lv2_instance_info(
    const sonicmoon_lv2_instance *instance) {
  return instance ? &instance->info : NULL;
}

bool sonicmoon_lv2_instance_in_place_broken(const sonicmoon_lv2_instance *instance) {
  return instance ? instance->in_place_broken : false;
}

double sonicmoon_lv2_instance_sample_rate(const sonicmoon_lv2_instance *instance) {
  return instance ? instance->sample_rate : 0.0;
}

uint32_t sonicmoon_lv2_instance_max_block_size(const sonicmoon_lv2_instance *instance) {
  return instance ? instance->max_block_size : 0;
}
