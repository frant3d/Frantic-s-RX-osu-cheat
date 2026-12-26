/* Beatmap event scheduler: converts hit objects into timed D/F press/release events. */
#define _POSIX_C_SOURCE 200809L
#include "scheduler.h"
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

/* One press or release generated from a parsed hit object. */
typedef struct {
    int base_time_ms;
    int key_index;
    int is_press;
} ScheduledEvent;

/* Sort events by hit time, using press-before-release for equal timestamps. */
static int compare_events(const void *a, const void *b) {
    const ScheduledEvent *ea = (const ScheduledEvent *)a;
    const ScheduledEvent *eb = (const ScheduledEvent *)b;
    if (ea->base_time_ms != eb->base_time_ms) {
        return (ea->base_time_ms > eb->base_time_ms) - (ea->base_time_ms < eb->base_time_ms);
    }
    return ea->is_press - eb->is_press;
}

/* Convert a base monotonic timestamp plus an offset into struct timespec. */
static void add_ms_to_timespec(const struct timespec *base, int64_t offset_ms, struct timespec *out) {
    int64_t total_ns = (int64_t)base->tv_sec * 1000000000LL + base->tv_nsec + offset_ms * 1000000LL;
    if (total_ns < 0) total_ns = 0;
    out->tv_sec = (time_t)(total_ns / 1000000000LL);
    out->tv_nsec = (long)(total_ns % 1000000000LL);
}

/* Calculate elapsed milliseconds on the monotonic scheduler clock. */
static int64_t elapsed_since_ms(const struct timespec *start) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return ((int64_t)(now.tv_sec - start->tv_sec) * 1000LL) +
           ((now.tv_nsec - start->tv_nsec) / 1000000LL);
}

/* Abort on quit or restart requests from the live keyboard listener. */
static int should_abort_loop(const LiveOffset *lo) {
    if (!lo) return 0;
    return !offset_is_running(lo) || offset_is_restart(lo);
}

/* Build, sort, and dispatch all D/F events while honoring pause and offset changes. */
void run_beatmap_scheduler(const OsuBeatmap *map, const SchedulerConfig *config) {
    if (!map || !config || config->start_index >= map->object_count) return;

    size_t count = map->object_count - config->start_index;
    size_t event_count = count * 2;
    ScheduledEvent *events = malloc(event_count * sizeof(ScheduledEvent));
    if (!events) return;

    // Relative timing starts at the first object, before the selected start_index.
    int base_map_time = map->hit_objects[0].time;
    int tap_dur = config->tap_duration_ms > 0 ? config->tap_duration_ms : 35;
    size_t idx = 0;

    for (size_t i = config->start_index; i < map->object_count; i++) {
        const HitObject *obj = &map->hit_objects[i];
        size_t rel_i = i - config->start_index;
        int key = (config->initial_key + (int)rel_i) % 2;

        int press_time = obj->time - base_map_time;
        int release_time = obj->end_time - base_map_time;

        if (release_time <= press_time) {
            release_time = press_time + tap_dur;

            if (i + 2 < map->object_count) {
                int next_same_key = map->hit_objects[i + 2].time - base_map_time;
                if (release_time >= next_same_key - 5) {
                    release_time = next_same_key - 5;
                }
            }
            if (release_time <= press_time) {
                release_time = press_time + 5;
            }
        }

        events[idx++] = (ScheduledEvent){ .base_time_ms = press_time,   .key_index = key, .is_press = 1 };
        events[idx++] = (ScheduledEvent){ .base_time_ms = release_time, .key_index = key, .is_press = 0 };
    }

    // Chronological sorting merges press/release events into one precise timeline.
    qsort(events, event_count, sizeof(ScheduledEvent), compare_events);

    struct timespec start_ts;
    clock_gettime(CLOCK_MONOTONIC, &start_ts);

    struct timespec short_sleep = { .tv_sec = 0, .tv_nsec = 5000000L };

    for (size_t i = 0; i < event_count; i++) {
        if (should_abort_loop(config->live_offset)) {
            break;
        }

        while (config->live_offset && !should_abort_loop(config->live_offset)) {
            if (offset_is_paused(config->live_offset)) {
                if (config->on_release) {
                    config->on_release(0, 0, config->user_data);
                    config->on_release(1, 0, config->user_data);
                }
                while (offset_is_paused(config->live_offset) && !should_abort_loop(config->live_offset)) {
                    nanosleep(&short_sleep, NULL);
                }
                if (should_abort_loop(config->live_offset)) break;
            }

            int current_offset = offset_get(config->live_offset);
            int64_t pause_shift = offset_get_pause_accum(config->live_offset);
            int64_t target_ms = (int64_t)events[i].base_time_ms + current_offset + pause_shift;
            if (target_ms < 0) target_ms = 0;

            int64_t now_ms = elapsed_since_ms(&start_ts);
            int64_t remaining = target_ms - now_ms;

            if (remaining > 15) {
                nanosleep(&short_sleep, NULL);
                continue;
            } else if (remaining > 0) {
                struct timespec target_ts;
                add_ms_to_timespec(&start_ts, target_ms, &target_ts);
                clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target_ts, NULL);
            }
            break;
        }

        if (should_abort_loop(config->live_offset)) {
            break;
        }

        int64_t now_ms = elapsed_since_ms(&start_ts);
        int64_t event_actual_ms = (int64_t)events[i].base_time_ms +
                                  offset_get(config->live_offset) +
                                  offset_get_pause_accum(config->live_offset);
        if (now_ms - event_actual_ms > 40) {
            continue;
        }

        if (events[i].is_press) {
            if (config->on_press) {
                config->on_press(events[i].key_index, (int)event_actual_ms, config->user_data);
            }
        } else {
            if (config->on_release) {
                config->on_release(events[i].key_index, (int)event_actual_ms, config->user_data);
            }
        }
    }

    // Ensure both keys are released on exit/restart
    if (config->on_release) {
        config->on_release(0, 0, config->user_data);
        config->on_release(1, 0, config->user_data);
    }

    free(events);
}

