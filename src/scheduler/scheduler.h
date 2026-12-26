#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <stddef.h>
#include "offset.h"
#include "parser.h"

/* Callback invoked when the scheduler emits a virtual key press or release. */
typedef void (*KeyEventCallback)(int key_index, int timestamp_ms, void *user_data);

/* Runtime scheduler settings, live controls, and callback context. */
typedef struct {
    int tap_duration_ms;
    LiveOffset *live_offset; // Live offset & abort controller
    size_t start_index;
    int initial_key;
    KeyEventCallback on_press;
    KeyEventCallback on_release;
    void *user_data;
} SchedulerConfig;

void run_beatmap_scheduler(const OsuBeatmap *map, const SchedulerConfig *config);

#endif

