/*
 * Sonicmoon LV2 bridge into JamesDSP.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Control-thread operations build a complete graph and atomically publish it.
 * The audio thread only reads the published graph and calls run(); no file I/O,
 * allocation, mutex, plugin discovery, or dlopen occurs in the audio callback.
 */

#include "jdsp_header.h"

#include <stdio.h>
#include <string.h>

#ifdef SONICMOON_ENABLE_LV2
#include "lv2_host.h"
#include <sched.h>
#include <stdlib.h>

typedef struct SonicmoonLv2PendingControl {
    char symbol[SONICMOON_LV2_SYMBOL_MAX];
    uint32_t value_bits;
    uint32_t pending;
} SonicmoonLv2PendingControl;

typedef struct SonicmoonLv2Graph {
    sonicmoon_lv2_host *host;
    sonicmoon_lv2_instance *instance;
    char uri[SONICMOON_LV2_URI_MAX];
    char bundle_path[SONICMOON_LV2_BUNDLE_PATH_MAX];
    SonicmoonLv2PendingControl controls[SONICMOON_LV2_MAX_PORTS];
    unsigned control_count;
} SonicmoonLv2Graph;

static void graph_free(SonicmoonLv2Graph *graph) {
    if (!graph) return;
    if (graph->instance) {
        sonicmoon_lv2_instance_deactivate(graph->instance);
        sonicmoon_lv2_instance_free(graph->instance);
    }
    if (graph->host) sonicmoon_lv2_host_free(graph->host);
    free(graph);
}

static void wait_for_lv2_readers(JamesDSPLib *jdsp) {
    /* Called only on a control/destruction thread, never from audio processing. */
    while (__atomic_load_n(&jdsp->lv2Readers, __ATOMIC_SEQ_CST) != 0u) {
        sched_yield();
    }
}

int JamesDSPLv2ListBundle(const char *bundlePath, char *output, size_t outputSize) {
    if (!bundlePath || !output || outputSize == 0) return SONICMOON_LV2_ERR_ARGUMENT;
    output[0] = '\0';

    sonicmoon_lv2_host *host = sonicmoon_lv2_host_new();
    if (!host) return SONICMOON_LV2_ERR_MEMORY;

    sonicmoon_lv2_status status = sonicmoon_lv2_host_add_bundle_path(host, bundlePath);
    if (status == SONICMOON_LV2_OK) status = sonicmoon_lv2_host_scan(host);
    if (status != SONICMOON_LV2_OK) {
        sonicmoon_lv2_host_free(host);
        return status;
    }

    const unsigned count = sonicmoon_lv2_host_plugin_count(host);
    size_t used = 0;
    for (unsigned i = 0; i < count; ++i) {
        const sonicmoon_lv2_plugin_info *info = sonicmoon_lv2_host_plugin_at(host, i);
        if (!info) continue;
        const int written = snprintf(output + used, outputSize - used,
                                     "%s\t%s\t%s\n",
                                     info->uri, info->name, info->author);
        if (written < 0 || (size_t)written >= outputSize - used) {
            output[outputSize - 1] = '\0';
            sonicmoon_lv2_host_free(host);
            return SONICMOON_LV2_ERR_LIMIT;
        }
        used += (size_t)written;
    }

    sonicmoon_lv2_host_free(host);
    return (int)count;
}

int JamesDSPLv2ListControls(const char *bundlePath, const char *pluginUri,
                              char *output, size_t outputSize) {
    if (!bundlePath || !pluginUri || !output || outputSize == 0)
        return SONICMOON_LV2_ERR_ARGUMENT;
    output[0] = '\0';
    sonicmoon_lv2_host *host = sonicmoon_lv2_host_new();
    if (!host) return SONICMOON_LV2_ERR_MEMORY;
    sonicmoon_lv2_status status = sonicmoon_lv2_host_add_bundle_path(host, bundlePath);
    if (status == SONICMOON_LV2_OK) status = sonicmoon_lv2_host_scan(host);
    if (status != SONICMOON_LV2_OK) {
        sonicmoon_lv2_host_free(host);
        return status;
    }
    const sonicmoon_lv2_plugin_info *info =
        sonicmoon_lv2_host_find_plugin(host, pluginUri);
    if (!info) {
        sonicmoon_lv2_host_free(host);
        return SONICMOON_LV2_ERR_NOT_FOUND;
    }
    size_t used = 0;
    int count = 0;
    for (unsigned i = 0; i < info->port_count; ++i) {
        const sonicmoon_lv2_port_info *port = &info->ports[i];
        if (port->kind != SONICMOON_LV2_PORT_CONTROL_INPUT) continue;
        const int written = snprintf(output + used, outputSize - used,
            "%s\t%s\t%.9g\t%.9g\t%.9g\t%d\n",
            port->symbol, port->name, port->minimum, port->maximum,
            port->default_value, port->is_toggled ? 1 : 0);
        if (written < 0 || (size_t)written >= outputSize - used) {
            output[outputSize - 1] = '\0';
            sonicmoon_lv2_host_free(host);
            return SONICMOON_LV2_ERR_LIMIT;
        }
        used += (size_t)written;
        ++count;
    }
    sonicmoon_lv2_host_free(host);
    return count;
}

int JamesDSPLv2LoadPlugin(JamesDSPLib *jdsp, const char *bundlePath, const char *pluginUri) {
    if (!jdsp || !bundlePath || !pluginUri || !pluginUri[0]) return SONICMOON_LV2_ERR_ARGUMENT;

    SonicmoonLv2Graph *next = calloc(1, sizeof(*next));
    if (!next) return SONICMOON_LV2_ERR_MEMORY;

    next->host = sonicmoon_lv2_host_new();
    if (!next->host) {
        graph_free(next);
        return SONICMOON_LV2_ERR_MEMORY;
    }

    sonicmoon_lv2_status status = sonicmoon_lv2_host_add_bundle_path(next->host, bundlePath);
    if (status == SONICMOON_LV2_OK) status = sonicmoon_lv2_host_scan(next->host);
    if (status != SONICMOON_LV2_OK) {
        graph_free(next);
        return status;
    }

    const sonicmoon_lv2_plugin_info *info =
        sonicmoon_lv2_host_find_plugin(next->host, pluginUri);
    if (!info) {
        graph_free(next);
        return SONICMOON_LV2_ERR_NOT_FOUND;
    }

    for (unsigned i = 0; i < info->port_count && next->control_count < SONICMOON_LV2_MAX_PORTS; ++i) {
        const sonicmoon_lv2_port_info *port = &info->ports[i];
        if (port->kind != SONICMOON_LV2_PORT_CONTROL_INPUT) continue;
        SonicmoonLv2PendingControl *control = &next->controls[next->control_count++];
        snprintf(control->symbol, sizeof(control->symbol), "%s", port->symbol);
        memcpy(&control->value_bits, &port->default_value, sizeof(control->value_bits));
        control->pending = 0u;
    }

    const double rate = jdsp->fs > 0.0f ? (double)jdsp->fs : 48000.0;
    const uint32_t maxBlock = (uint32_t)(jdsp->blockSizeMax > 0
        ? jdsp->blockSizeMax : JDSP_MAX_BLOCK_SIZE);

    char error[256] = {0};
    status = sonicmoon_lv2_host_instantiate(next->host, pluginUri, rate, maxBlock,
                                            &next->instance, error, sizeof(error));
    if (status != SONICMOON_LV2_OK) {
        graph_free(next);
        return status;
    }

    status = sonicmoon_lv2_instance_activate(next->instance);
    if (status != SONICMOON_LV2_OK) {
        graph_free(next);
        return status;
    }

    snprintf(next->uri, sizeof(next->uri), "%s", pluginUri);
    snprintf(next->bundle_path, sizeof(next->bundle_path), "%s", bundlePath);

    SonicmoonLv2Graph *old = (SonicmoonLv2Graph *)__atomic_exchange_n(
        &jdsp->lv2Graph, (void *)next, __ATOMIC_SEQ_CST);
    wait_for_lv2_readers(jdsp);
    graph_free(old);
    return SONICMOON_LV2_OK;
}

int JamesDSPLv2SetControl(JamesDSPLib *jdsp, const char *symbol, float value) {
    if (!jdsp || !symbol || !symbol[0]) return SONICMOON_LV2_ERR_ARGUMENT;
    __atomic_add_fetch(&jdsp->lv2Readers, 1u, __ATOMIC_SEQ_CST);
    SonicmoonLv2Graph *graph = (SonicmoonLv2Graph *)__atomic_load_n(
        &jdsp->lv2Graph, __ATOMIC_SEQ_CST);
    int result = SONICMOON_LV2_ERR_NOT_FOUND;
    if (graph) {
        for (unsigned i = 0; i < graph->control_count; ++i) {
            SonicmoonLv2PendingControl *control = &graph->controls[i];
            if (strcmp(control->symbol, symbol) == 0) {
                uint32_t valueBits = 0;
                memcpy(&valueBits, &value, sizeof(valueBits));
                __atomic_store_n(&control->value_bits, valueBits, __ATOMIC_RELEASE);
                __atomic_store_n(&control->pending, 1u, __ATOMIC_RELEASE);
                result = SONICMOON_LV2_OK;
                break;
            }
        }
    }
    __atomic_sub_fetch(&jdsp->lv2Readers, 1u, __ATOMIC_SEQ_CST);
    return result;
}

void JamesDSPLv2UnloadPlugin(JamesDSPLib *jdsp) {
    if (!jdsp) return;
    SonicmoonLv2Graph *old = (SonicmoonLv2Graph *)__atomic_exchange_n(
        &jdsp->lv2Graph, (void *)0, __ATOMIC_SEQ_CST);
    wait_for_lv2_readers(jdsp);
    graph_free(old);
}

int JamesDSPLv2GetActivePlugin(JamesDSPLib *jdsp, char *output, size_t outputSize) {
    if (!jdsp || !output || outputSize == 0) return SONICMOON_LV2_ERR_ARGUMENT;
    output[0] = '\0';
    __atomic_add_fetch(&jdsp->lv2Readers, 1u, __ATOMIC_SEQ_CST);
    SonicmoonLv2Graph *graph = (SonicmoonLv2Graph *)__atomic_load_n(
        &jdsp->lv2Graph, __ATOMIC_SEQ_CST);
    if (graph) snprintf(output, outputSize, "%s", graph->uri);
    __atomic_sub_fetch(&jdsp->lv2Readers, 1u, __ATOMIC_SEQ_CST);
    return graph ? SONICMOON_LV2_OK : SONICMOON_LV2_ERR_NOT_FOUND;
}

void JamesDSPLv2Process(JamesDSPLib *jdsp, size_t frames) {
    if (!jdsp || !jdsp->tmpBuffer[0] || !jdsp->tmpBuffer[1] ||
        frames == 0 || frames > JDSP_MAX_BLOCK_SIZE) return;

    __atomic_add_fetch(&jdsp->lv2Readers, 1u, __ATOMIC_SEQ_CST);
    SonicmoonLv2Graph *graph = (SonicmoonLv2Graph *)__atomic_load_n(
        &jdsp->lv2Graph, __ATOMIC_SEQ_CST);
    if (graph && graph->instance) {
        for (unsigned i = 0; i < graph->control_count; ++i) {
            SonicmoonLv2PendingControl *control = &graph->controls[i];
            if (__atomic_exchange_n(&control->pending, 0u, __ATOMIC_ACQ_REL)) {
                uint32_t bits = __atomic_load_n(&control->value_bits, __ATOMIC_ACQUIRE);
                float value = 0.0f;
                memcpy(&value, &bits, sizeof(value));
                (void)sonicmoon_lv2_instance_set_control(graph->instance, control->symbol, value);
            }
        }
        (void)sonicmoon_lv2_instance_run(graph->instance,
                                         jdsp->tmpBuffer[0],
                                         jdsp->tmpBuffer[1],
                                         (uint32_t)frames);
    }
    __atomic_sub_fetch(&jdsp->lv2Readers, 1u, __ATOMIC_SEQ_CST);
}

void JamesDSPLv2RefreshSampleRate(JamesDSPLib *jdsp) {
    if (!jdsp) return;
    char bundlePath[SONICMOON_LV2_BUNDLE_PATH_MAX] = {0};
    char pluginUri[SONICMOON_LV2_URI_MAX] = {0};
    __atomic_add_fetch(&jdsp->lv2Readers, 1u, __ATOMIC_SEQ_CST);
    SonicmoonLv2Graph *graph = (SonicmoonLv2Graph *)__atomic_load_n(
        &jdsp->lv2Graph, __ATOMIC_SEQ_CST);
    if (graph) {
        snprintf(bundlePath, sizeof(bundlePath), "%s", graph->bundle_path);
        snprintf(pluginUri, sizeof(pluginUri), "%s", graph->uri);
    }
    __atomic_sub_fetch(&jdsp->lv2Readers, 1u, __ATOMIC_SEQ_CST);
    if (bundlePath[0] && pluginUri[0])
        (void)JamesDSPLv2LoadPlugin(jdsp, bundlePath, pluginUri);
}

void JamesDSPLv2Shutdown(JamesDSPLib *jdsp) {
    JamesDSPLv2UnloadPlugin(jdsp);
}

#else

int JamesDSPLv2ListBundle(const char *bundlePath, char *output, size_t outputSize) {
    (void)bundlePath;
    if (output && outputSize) output[0] = '\0';
    return -7;
}
int JamesDSPLv2ListControls(const char *bundlePath, const char *pluginUri, char *output, size_t outputSize) {
    (void)bundlePath; (void)pluginUri;
    if (output && outputSize) output[0] = '\0';
    return -7;
}
int JamesDSPLv2SetControl(JamesDSPLib *jdsp, const char *symbol, float value) {
    (void)jdsp; (void)symbol; (void)value;
    return -7;
}
int JamesDSPLv2LoadPlugin(JamesDSPLib *jdsp, const char *bundlePath, const char *pluginUri) {
    (void)jdsp; (void)bundlePath; (void)pluginUri;
    return -7;
}
void JamesDSPLv2UnloadPlugin(JamesDSPLib *jdsp) { (void)jdsp; }
int JamesDSPLv2GetActivePlugin(JamesDSPLib *jdsp, char *output, size_t outputSize) {
    (void)jdsp;
    if (output && outputSize) output[0] = '\0';
    return -7;
}
void JamesDSPLv2Process(JamesDSPLib *jdsp, size_t frames) { (void)jdsp; (void)frames; }
void JamesDSPLv2RefreshSampleRate(JamesDSPLib *jdsp) { (void)jdsp; }
void JamesDSPLv2Shutdown(JamesDSPLib *jdsp) { (void)jdsp; }

#endif
