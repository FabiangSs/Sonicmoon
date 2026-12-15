/*
 * Sonicmoon LV2 host — port and metadata collection.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Reads the metadata that the UI and the audio setup need: audio ports, control
 * ports, their ranges and units. All of this happens on the control thread.
 */

#include "lv2_internal.h"

#include <stdlib.h>
#include <string.h>

#define SONICMOON_LV2_CORE_AUDIO_PORT "http://lv2plug.in/ns/lv2core#AudioPort"
#define SONICMOON_LV2_CORE_INPUT_PORT "http://lv2plug.in/ns/lv2core#InputPort"
#define SONICMOON_LV2_CORE_OUTPUT_PORT "http://lv2plug.in/ns/lv2core#OutputPort"
#define SONICMOON_LV2_CORE_CONTROL_PORT "http://lv2plug.in/ns/lv2core#ControlPort"
#define SONICMOON_LV2_CORE_TOGGLED "http://lv2plug.in/ns/lv2core#toggled"
#define SONICMOON_LV2_CORE_INTEGER "http://lv2plug.in/ns/lv2core#integer"

sonicmoon_lv2_status sonicmoon_lv2_collect_ports(sonicmoon_lv2_host *host,
                                                const LilvPlugin *plugin,
                                                sonicmoon_lv2_plugin_info *info) {
  if (!host || !plugin || !info) {
    return SONICMOON_LV2_ERR_ARGUMENT;
  }

  LilvWorld *world = host->world;

  LilvNode *audio_port = lilv_new_uri(world, SONICMOON_LV2_CORE_AUDIO_PORT);
  LilvNode *input_port = lilv_new_uri(world, SONICMOON_LV2_CORE_INPUT_PORT);
  LilvNode *output_port = lilv_new_uri(world, SONICMOON_LV2_CORE_OUTPUT_PORT);
  LilvNode *control_port = lilv_new_uri(world, SONICMOON_LV2_CORE_CONTROL_PORT);
  LilvNode *toggled = lilv_new_uri(world, SONICMOON_LV2_CORE_TOGGLED);
  LilvNode *integer = lilv_new_uri(world, SONICMOON_LV2_CORE_INTEGER);

  if (!audio_port || !input_port || !output_port || !control_port || !toggled || !integer) {
    lilv_node_free(audio_port);
    lilv_node_free(input_port);
    lilv_node_free(output_port);
    lilv_node_free(control_port);
    lilv_node_free(toggled);
    lilv_node_free(integer);
    return SONICMOON_LV2_ERR_MEMORY;
  }

  info->port_count = 0;
  info->audio_input_count = 0;
  info->audio_output_count = 0;

  const uint32_t port_total = lilv_plugin_get_num_ports(plugin);

  for (uint32_t index = 0; index < port_total; ++index) {
    const LilvPort *port = lilv_plugin_get_port_by_index(plugin, index);
    if (!port) {
      continue;
    }

    if (info->port_count >= SONICMOON_LV2_MAX_PORTS) {
      sonicmoon_lv2_logw("plugin has more than %d ports; extra ports are ignored",
                         SONICMOON_LV2_MAX_PORTS);
      break;
    }

    sonicmoon_lv2_port_info *port_info = &info->ports[info->port_count];
    memset(port_info, 0, sizeof(*port_info));
    port_info->index = index;
    port_info->minimum = 0.0f;
    port_info->maximum = 1.0f;
    port_info->default_value = 0.0f;

    const LilvNode *symbol = lilv_port_get_symbol(plugin, port);
    if (symbol) {
      sonicmoon_lv2_copy_text(port_info->symbol, sizeof(port_info->symbol),
                              lilv_node_as_string(symbol));
    }

    LilvNode *name = lilv_port_get_name(plugin, port);
    if (name) {
      sonicmoon_lv2_copy_text(port_info->name, sizeof(port_info->name),
                              lilv_node_as_string(name));
      lilv_node_free(name);
    }
    if (port_info->name[0] == '\0') {
      sonicmoon_lv2_copy_text(port_info->name, sizeof(port_info->name), port_info->symbol);
    }

    if (lilv_port_is_a(plugin, port, audio_port)) {
      if (lilv_port_is_a(plugin, port, input_port)) {
        port_info->kind = SONICMOON_LV2_PORT_AUDIO_INPUT;
        info->audio_input_count += 1;
      } else if (lilv_port_is_a(plugin, port, output_port)) {
        port_info->kind = SONICMOON_LV2_PORT_AUDIO_OUTPUT;
        info->audio_output_count += 1;
      } else {
        port_info->kind = SONICMOON_LV2_PORT_UNKNOWN;
      }
    } else if (lilv_port_is_a(plugin, port, control_port)) {
      LilvNode *range_default = NULL;
      LilvNode *range_minimum = NULL;
      LilvNode *range_maximum = NULL;
      lilv_port_get_range(plugin, port, &range_default, &range_minimum, &range_maximum);

      if (range_minimum && lilv_node_is_float(range_minimum)) {
        port_info->minimum = lilv_node_as_float(range_minimum);
      }
      if (range_maximum && lilv_node_is_float(range_maximum)) {
        port_info->maximum = lilv_node_as_float(range_maximum);
      }
      if (range_default && lilv_node_is_float(range_default)) {
        port_info->default_value = lilv_node_as_float(range_default);
      }

      lilv_node_free(range_default);
      lilv_node_free(range_minimum);
      lilv_node_free(range_maximum);

      port_info->is_integer = lilv_port_has_property(plugin, port, integer);
      port_info->is_toggled = lilv_port_has_property(plugin, port, toggled);

      if (lilv_port_is_a(plugin, port, input_port)) {
        port_info->kind = SONICMOON_LV2_PORT_CONTROL_INPUT;
      } else if (lilv_port_is_a(plugin, port, output_port)) {
        port_info->kind = SONICMOON_LV2_PORT_CONTROL_OUTPUT;
      } else {
        port_info->kind = SONICMOON_LV2_PORT_UNKNOWN;
      }
    } else {
      port_info->kind = SONICMOON_LV2_PORT_UNKNOWN;
    }

    info->port_count += 1;
  }

  info->is_stereo_effect =
      (info->audio_input_count == 2 && info->audio_output_count == 2);

  lilv_node_free(audio_port);
  lilv_node_free(input_port);
  lilv_node_free(output_port);
  lilv_node_free(control_port);
  lilv_node_free(toggled);
  lilv_node_free(integer);

  return SONICMOON_LV2_OK;
}
