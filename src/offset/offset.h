#ifndef OFFSET_H
#define OFFSET_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>

/* Atomic shared state plus the listener thread fields. */
typedef struct {
    atomic_int offset_ms;        // Live timing offset in milliseconds
    atomic_int running;          // 1 while active, 0 to quit
    atomic_int paused;           // 1 while paused (ESC), 0 while playing
    atomic_int restart;          // 1 when R is pressed to restart the map
    atomic_llong pause_accum_ms; // Total milliseconds spent paused
    int step_ms;                 // Adjustment step per arrow press
    pthread_t thread;
    int thread_active;
} LiveOffset;

void offset_init(LiveOffset *lo, int initial_offset_ms, int step_ms);
void offset_reset_run_state(LiveOffset *lo);
int offset_start_listener(LiveOffset *lo);
int offset_get(const LiveOffset *lo);
int offset_is_running(const LiveOffset *lo);
int offset_is_paused(const LiveOffset *lo);
int offset_is_restart(const LiveOffset *lo);
int64_t offset_get_pause_accum(const LiveOffset *lo);
void offset_stop(LiveOffset *lo);

#endif

