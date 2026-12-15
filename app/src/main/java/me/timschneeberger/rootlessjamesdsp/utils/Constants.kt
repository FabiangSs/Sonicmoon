package me.timschneeberger.rootlessjamesdsp.utils

import me.timschneeberger.rootlessjamesdsp.BuildConfig

object Constants {
    // App-relevant preference namespaces
    const val PREF_APP = "application"
    const val PREF_VAR = "variable"

    // DSP-relevant preference namespaces
    const val PREF_CONVOLVER = "dsp_convolver"
    const val PREF_LIVEPROG = "dsp_liveprog"
    const val PREF_OUTPUT = "dsp_output_control"

    // Default string values
    const val DEFAULT_CONVOLVER_ADVIMP = "-80;-100;0;0;0;0"

    // Intent actions
    const val ACTION_PREFERENCES_UPDATED = BuildConfig.APPLICATION_ID + ".action.preferences.UPDATED"
    const val ACTION_SAMPLE_RATE_UPDATED = BuildConfig.APPLICATION_ID + ".action.sample_rate.UPDATED"
    const val ACTION_PRESET_LOADED = BuildConfig.APPLICATION_ID + ".action.preset.LOADED"
    const val ACTION_SESSION_CHANGED = BuildConfig.APPLICATION_ID + ".action.session.CHANGED"
    const val ACTION_SERVICE_STARTED = BuildConfig.APPLICATION_ID + ".action.service.STARTED"
    const val ACTION_SERVICE_STOPPED = BuildConfig.APPLICATION_ID + ".action.service.STOPPED"
    const val ACTION_SERVICE_RELOAD_LIVEPROG = BuildConfig.APPLICATION_ID + ".action.service.RELOAD_LIVEPROG"
    /* Fast slider path: applies one slider value without recompiling. */
    const val ACTION_SERVICE_LIVEPROG_SLIDER = BuildConfig.APPLICATION_ID + ".action.service.LIVEPROG_SLIDER"
    const val ACTION_SERVICE_HARD_REBOOT_CORE = BuildConfig.APPLICATION_ID + ".action.service.HARD_REBOOT_CORE"
    const val ACTION_SERVICE_SOFT_REBOOT_CORE = BuildConfig.APPLICATION_ID + ".action.service.SOFT_REBOOT_CORE"
    const val ACTION_PROCESSOR_MESSAGE = BuildConfig.APPLICATION_ID + ".action.service.PROCESSOR_MESSAGE"
    const val ACTION_DISCARD_AUTHORIZATION = BuildConfig.APPLICATION_ID + ".action.service.DISCARD_AUTHORIZATION"
    const val ACTION_REPORT_SAMPLE_RATE = BuildConfig.APPLICATION_ID + ".action.service.REPORT_SAMPLE_RATE"
    const val ACTION_BACKUP_RESTORED = BuildConfig.APPLICATION_ID + ".action.backup.RESTORED"
    const val ACTION_LV2_LOAD_PLUGIN = BuildConfig.APPLICATION_ID + ".action.lv2.LOAD_PLUGIN"
    const val ACTION_LV2_UNLOAD_PLUGIN = BuildConfig.APPLICATION_ID + ".action.lv2.UNLOAD_PLUGIN"
    const val ACTION_LV2_SET_CONTROL = BuildConfig.APPLICATION_ID + ".action.lv2.SET_CONTROL"


    // Intent extras
    const val EXTRA_SAMPLE_RATE = BuildConfig.APPLICATION_ID + ".extra.service.SAMPLE_RATE"
    const val EXTRA_LIVEPROG_SLIDER_INDEX = BuildConfig.APPLICATION_ID + ".extra.liveprog.SLIDER_INDEX"
    const val EXTRA_LIVEPROG_SLIDER_VALUE = BuildConfig.APPLICATION_ID + ".extra.liveprog.SLIDER_VALUE"
    const val EXTRA_LV2_BUNDLE_PATH = BuildConfig.APPLICATION_ID + ".extra.lv2.BUNDLE_PATH"
    const val EXTRA_LV2_PLUGIN_URI = BuildConfig.APPLICATION_ID + ".extra.lv2.PLUGIN_URI"
    const val EXTRA_LV2_CONTROL_SYMBOL = BuildConfig.APPLICATION_ID + ".extra.lv2.CONTROL_SYMBOL"
    const val EXTRA_LV2_CONTROL_VALUE = BuildConfig.APPLICATION_ID + ".extra.lv2.CONTROL_VALUE"

}