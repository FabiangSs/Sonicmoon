/*
 * Sonicmoon LV2 host — native discovery/processing test.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Run with the staged bundle directory as the first argument:
 *   sonicmoon_lv2_tests <path to sonicmoon-gain.lv2>
 *
 * It covers the acceptance points of this stage that can be checked without a
 * device: discovery, metadata, port ranges, instantiation, in-place processing,
 * control changes, bypass, error paths and repeated load/unload.
 */

#include "lv2_buffers.h"
#include "lv2_chain.h"
#include "lv2_host.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define EXPECTED_URI "https://sonicmoon.dev/lv2/gain"
#define TEST_SAMPLE_RATE 48000.0
#define TEST_BLOCK 480u
#define TEST_MAX_BLOCK 1024u
#define TEST_TOLERANCE 1e-6f
#define LOAD_UNLOAD_CYCLES 20

static int g_checks = 0;
static int g_failures = 0;

static void check(bool condition, const char *description) {
  g_checks += 1;
  if (condition) {
    printf("ok   %s\n", description);
  } else {
    g_failures += 1;
    printf("FAIL %s\n", description);
  }
}

static bool is_directory(const char *path) {
  struct stat info;
  return (stat(path, &info) == 0) && S_ISDIR(info.st_mode);
}

static void fill_signal(float *left, float *right, uint32_t frames) {
  for (uint32_t i = 0; i < frames; ++i) {
    const float phase = (float)i / (float)frames;
    left[i] = sinf(phase * 6.2831853f) * 0.5f;
    right[i] = cosf(phase * 6.2831853f) * 0.25f;
  }
}

static bool buffers_match(const float *expected, const float *actual, uint32_t frames) {
  for (uint32_t i = 0; i < frames; ++i) {
    if (fabsf(expected[i] - actual[i]) > TEST_TOLERANCE) {
      printf("     mismatch at sample %u: expected %f, got %f\n", i, (double)expected[i],
             (double)actual[i]);
      return false;
    }
  }
  return true;
}

static const sonicmoon_lv2_port_info *find_port(const sonicmoon_lv2_plugin_info *info,
                                                const char *symbol) {
  for (uint32_t i = 0; i < info->port_count; ++i) {
    if (strcmp(info->ports[i].symbol, symbol) == 0) {
      return &info->ports[i];
    }
  }
  return NULL;
}

int main(int argc, char **argv) {
  const char *bundle_dir = (argc > 1) ? argv[1] : "bundle/sonicmoon-gain.lv2";

  printf("Sonicmoon LV2 host test\n");
  printf("bundle: %s\n", bundle_dir);

  check(is_directory(bundle_dir), "bundle directory exists");

  sonicmoon_lv2_host *host = sonicmoon_lv2_host_new();
  check(host != NULL, "host can be created");
  if (!host) {
    printf("\n%d check(s), %d failure(s)\n", g_checks, g_failures);
    return 1;
  }

  check(sonicmoon_lv2_host_add_bundle_path(host, bundle_dir) == SONICMOON_LV2_OK,
        "private bundle path is accepted");
  check(sonicmoon_lv2_host_bundle_path_count(host) == 1, "bundle path count is 1");
  check(sonicmoon_lv2_host_scan(host) == SONICMOON_LV2_OK, "bundle scan succeeds");
  check(sonicmoon_lv2_host_plugin_count(host) == 1, "exactly one plugin is discovered");

  const sonicmoon_lv2_plugin_info *info = sonicmoon_lv2_host_plugin_at(host, 0);
  check(info != NULL, "plugin info is available");
  if (!info) {
    sonicmoon_lv2_host_free(host);
    printf("\n%d check(s), %d failure(s)\n", g_checks, g_failures);
    return 1;
  }

  check(strcmp(info->uri, EXPECTED_URI) == 0, "plugin URI matches the manifest");
  check(info->name[0] != '\0', "plugin name is present");
  check(info->is_stereo_effect, "plugin is detected as a stereo effect");
  check(info->audio_input_count == 2, "plugin has two audio inputs");
  check(info->audio_output_count == 2, "plugin has two audio outputs");
  check(sonicmoon_lv2_host_find_plugin(host, EXPECTED_URI) == info,
        "plugin can be found by URI");
  check(sonicmoon_lv2_host_find_plugin(host, "https://example.invalid/missing") == NULL,
        "unknown URI is not found");
  check(sonicmoon_lv2_host_plugin_at(host, 1) == NULL, "index past the end returns NULL");

  const sonicmoon_lv2_port_info *gain_port = find_port(info, "gain");
  check(gain_port != NULL, "gain control port is exposed");
  if (gain_port) {
    check(gain_port->kind == SONICMOON_LV2_PORT_CONTROL_INPUT, "gain is a control input");
    check(fabsf(gain_port->minimum - 0.0f) < TEST_TOLERANCE, "gain minimum is 0");
    check(fabsf(gain_port->maximum - 4.0f) < TEST_TOLERANCE, "gain maximum is 4");
    check(fabsf(gain_port->default_value - 1.0f) < TEST_TOLERANCE, "gain default is 1");
    check(gain_port->index == 4, "gain port index is 4");
  }

  const sonicmoon_lv2_port_info *bypass_port = find_port(info, "bypass");
  check(bypass_port != NULL, "bypass control port is exposed");
  if (bypass_port) {
    check(bypass_port->is_toggled, "bypass is declared as toggled");
  }

  sonicmoon_lv2_instance *instance = NULL;
  char error[256];
  sonicmoon_lv2_status status = sonicmoon_lv2_host_instantiate(
      host, EXPECTED_URI, TEST_SAMPLE_RATE, TEST_MAX_BLOCK, &instance, error, sizeof(error));
  check(status == SONICMOON_LV2_OK, "plugin can be instantiated");
  if (status != SONICMOON_LV2_OK) {
    printf("     instantiate error: %s\n", error);
    sonicmoon_lv2_host_free(host);
    printf("\n%d check(s), %d failure(s)\n", g_checks, g_failures);
    return 1;
  }

  check(instance != NULL, "instance pointer is set");
  check(sonicmoon_lv2_instance_sample_rate(instance) == TEST_SAMPLE_RATE,
        "instance keeps the negotiated sample rate");
  check(sonicmoon_lv2_instance_max_block_size(instance) == TEST_MAX_BLOCK,
        "instance keeps the negotiated block size");
  check(sonicmoon_lv2_instance_info(instance) != NULL, "instance exposes plugin info");
  check(!sonicmoon_lv2_instance_in_place_broken(instance),
        "gain plugin supports in-place processing");

  float left[TEST_BLOCK];
  float right[TEST_BLOCK];
  float expected_left[TEST_BLOCK];
  float expected_right[TEST_BLOCK];

  fill_signal(left, right, TEST_BLOCK);

  check(sonicmoon_lv2_instance_run(instance, left, right, TEST_BLOCK) ==
            SONICMOON_LV2_ERR_STATE,
        "run before activate is refused");

  check(sonicmoon_lv2_instance_activate(instance) == SONICMOON_LV2_OK, "instance activates");

  check(sonicmoon_lv2_instance_run(instance, left, right, TEST_MAX_BLOCK + 1) ==
            SONICMOON_LV2_ERR_BLOCK_SIZE,
        "block larger than negotiated maximum is refused");

  /* Unity gain must be transparent. */
  memcpy(expected_left, left, sizeof(left));
  memcpy(expected_right, right, sizeof(right));

  check(sonicmoon_lv2_instance_run(instance, left, right, TEST_BLOCK) == SONICMOON_LV2_OK,
        "in-place run succeeds");
  check(buffers_match(expected_left, left, TEST_BLOCK) &&
            buffers_match(expected_right, right, TEST_BLOCK),
        "unity gain is transparent on both channels");

  /* Half gain. */
  check(sonicmoon_lv2_instance_set_control(instance, "gain", 0.5f) == SONICMOON_LV2_OK,
        "gain control accepts a new value");

  for (uint32_t i = 0; i < TEST_BLOCK; ++i) {
    expected_left[i] *= 0.5f;
    expected_right[i] *= 0.5f;
  }

  check(sonicmoon_lv2_instance_run(instance, left, right, TEST_BLOCK) == SONICMOON_LV2_OK,
        "run with half gain succeeds");
  check(buffers_match(expected_left, left, TEST_BLOCK) &&
            buffers_match(expected_right, right, TEST_BLOCK),
        "half gain scales both channels");

  /* Bypass must pass the dry signal, even with half gain. */
  check(sonicmoon_lv2_instance_set_control(instance, "bypass", 1.0f) == SONICMOON_LV2_OK,
        "bypass control accepts a new value");

  fill_signal(left, right, TEST_BLOCK);
  memcpy(expected_left, left, sizeof(left));
  memcpy(expected_right, right, sizeof(right));

  check(sonicmoon_lv2_instance_run(instance, left, right, TEST_BLOCK) == SONICMOON_LV2_OK,
        "run while bypassed succeeds");
  check(buffers_match(expected_left, left, TEST_BLOCK) &&
            buffers_match(expected_right, right, TEST_BLOCK),
        "bypass passes the dry signal");

  float stored = 0.0f;
  check(sonicmoon_lv2_instance_get_control(instance, "gain", &stored) == SONICMOON_LV2_OK,
        "gain value can be read back");
  check(fabsf(stored - 0.5f) < TEST_TOLERANCE, "gain value is still 0.5");
  check(sonicmoon_lv2_instance_set_control(instance, "missing_control", 1.0f) ==
            SONICMOON_LV2_ERR_NOT_FOUND,
        "unknown control symbol is refused");

  check(sonicmoon_lv2_instance_set_control(instance, "bypass", 0.0f) == SONICMOON_LV2_OK,
        "bypass can be cleared again");

  /* Runtime chain. */
  sonicmoon_lv2_chain *chain = sonicmoon_lv2_chain_new(TEST_MAX_BLOCK);
  check(chain != NULL, "chain can be created");
  check(sonicmoon_lv2_chain_add(chain, instance) == SONICMOON_LV2_OK,
        "activated instance can be added to the chain");

  fill_signal(left, right, TEST_BLOCK);
  for (uint32_t i = 0; i < TEST_BLOCK; ++i) {
    expected_left[i] = left[i] * 0.5f;
    expected_right[i] = right[i] * 0.5f;
  }

  check(sonicmoon_lv2_chain_run(chain, left, right, TEST_BLOCK) == SONICMOON_LV2_OK,
        "chain run succeeds");
  check(buffers_match(expected_left, left, TEST_BLOCK) &&
            buffers_match(expected_right, right, TEST_BLOCK),
        "chain applies the plugin in order");

  sonicmoon_lv2_chain_set_bypass(chain, true);
  check(sonicmoon_lv2_chain_bypass(chain), "chain bypass flag can be set");

  fill_signal(left, right, TEST_BLOCK);
  memcpy(expected_left, left, sizeof(left));
  memcpy(expected_right, right, sizeof(right));

  check(sonicmoon_lv2_chain_run(chain, left, right, TEST_BLOCK) == SONICMOON_LV2_OK,
        "bypassed chain run succeeds");
  check(buffers_match(expected_left, left, TEST_BLOCK) &&
            buffers_match(expected_right, right, TEST_BLOCK),
        "bypassed chain is transparent");

  check(sonicmoon_lv2_chain_remove_all(chain) == SONICMOON_LV2_OK,
        "chain can drop its instances");
  check(sonicmoon_lv2_chain_count(chain) == 0, "chain count is zero after removal");

  sonicmoon_lv2_chain_free(chain);

  check(sonicmoon_lv2_instance_deactivate(instance) == SONICMOON_LV2_OK,
        "instance deactivates");
  sonicmoon_lv2_instance_free(instance);

  /* Repeated load/unload must not leak or crash. */
  bool cycles_ok = true;
  for (int cycle = 0; cycle < LOAD_UNLOAD_CYCLES; ++cycle) {
    sonicmoon_lv2_instance *temporary = NULL;
    if (sonicmoon_lv2_host_instantiate(host, EXPECTED_URI, TEST_SAMPLE_RATE, TEST_BLOCK,
                                       &temporary, error, sizeof(error)) != SONICMOON_LV2_OK) {
      cycles_ok = false;
      printf("     cycle %d instantiate error: %s\n", cycle, error);
      break;
    }
    if (sonicmoon_lv2_instance_activate(temporary) != SONICMOON_LV2_OK) {
      cycles_ok = false;
      sonicmoon_lv2_instance_free(temporary);
      break;
    }
    fill_signal(left, right, TEST_BLOCK);
    if (sonicmoon_lv2_instance_run(temporary, left, right, TEST_BLOCK) != SONICMOON_LV2_OK) {
      cycles_ok = false;
      sonicmoon_lv2_instance_free(temporary);
      break;
    }
    sonicmoon_lv2_instance_free(temporary);
  }
  check(cycles_ok, "repeated load, process and unload succeeds");

  check(sonicmoon_lv2_instance_set_control(NULL, "gain", 0.0f) ==
            SONICMOON_LV2_ERR_ARGUMENT,
        "NULL instance is refused");
  check(sonicmoon_lv2_status_string(SONICMOON_LV2_ERR_INSTANTIATE) != NULL,
        "status text is available");

  sonicmoon_lv2_host_free(host);

  printf("\n%d check(s), %d failure(s)\n", g_checks, g_failures);
  return (g_failures == 0) ? 0 : 1;
}
