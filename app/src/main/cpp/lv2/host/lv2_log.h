/*
 * Sonicmoon LV2 host — small logging shim.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SONICMOON_LV2_LOG_H
#define SONICMOON_LV2_LOG_H

#ifdef __ANDROID__
#include <android/log.h>
#define SONICMOON_LV2_LOG_TAG "SonicmoonLv2"
#define sonicmoon_lv2_logi(...) \
  __android_log_print(ANDROID_LOG_INFO, SONICMOON_LV2_LOG_TAG, __VA_ARGS__)
#define sonicmoon_lv2_logw(...) \
  __android_log_print(ANDROID_LOG_WARN, SONICMOON_LV2_LOG_TAG, __VA_ARGS__)
#define sonicmoon_lv2_loge(...) \
  __android_log_print(ANDROID_LOG_ERROR, SONICMOON_LV2_LOG_TAG, __VA_ARGS__)
#else
#include <stdio.h>
#define sonicmoon_lv2_logi(...)                       \
  do {                                                \
    fprintf(stdout, "I/SonicmoonLv2: " __VA_ARGS__);  \
    fputc('\n', stdout);                              \
    fflush(stdout);                                   \
  } while (0)
#define sonicmoon_lv2_logw(...)                       \
  do {                                                \
    fprintf(stderr, "W/SonicmoonLv2: " __VA_ARGS__);  \
    fputc('\n', stderr);                              \
  } while (0)
#define sonicmoon_lv2_loge(...)                       \
  do {                                                \
    fprintf(stderr, "E/SonicmoonLv2: " __VA_ARGS__);  \
    fputc('\n', stderr);                              \
  } while (0)
#endif

#endif /* SONICMOON_LV2_LOG_H */
