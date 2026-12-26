/* Live keyboard control thread: offset adjustment, pause/resume, restart, and quit. */
#define _POSIX_C_SOURCE 200809L
#include "offset.h"
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

/* Limit the number of simultaneously monitored Linux input devices. */
#define MAX_KEYBOARDS 32
#define BITS_PER_LONG (sizeof(long) * 8)
#define NBITS(x) ((((x) - 1) / BITS_PER_LONG) + 1)
#define TEST_BIT(bit, array) ((array[(bit) / BITS_PER_LONG] >> ((bit) % BITS_PER_LONG)) & 1)

/* Monotonic milliseconds are used so system-clock changes cannot affect timing. */
static int64_t now_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + (ts.tv_nsec / 1000000LL);
}

/* Confirm a device supports EV_KEY and all controls needed by this program. */
static int has_keyboard_keys(int fd) {
    unsigned long evbit[NBITS(EV_MAX)] = {0};
    unsigned long keybit[NBITS(KEY_MAX)] = {0};

    if (ioctl(fd, EVIOCGBIT(0, sizeof(evbit)), evbit) < 0) return 0;
    if (!TEST_BIT(EV_KEY, evbit)) return 0;

    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybit)), keybit) < 0) return 0;
    return TEST_BIT(KEY_D, keybit) && TEST_BIT(KEY_F, keybit) && TEST_BIT(KEY_ESC, keybit);
}

/* Poll physical keyboards; virtual uinput keyboard is excluded by device name. */
static void *listener_worker(void *arg) {
    LiveOffset *lo = (LiveOffset *)arg;

    DIR *dir = opendir("/dev/input");
    if (!dir) return NULL;

    struct pollfd fds[MAX_KEYBOARDS];
    int nfds = 0;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && nfds < MAX_KEYBOARDS) {
        if (strncmp(entry->d_name, "event", 5) != 0) continue;

        char path[280];
        snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);

        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;

        char name[256] = "";
        ioctl(fd, EVIOCGNAME(sizeof(name)), name);

        if (strcmp(name, "osu-virtual-kb") == 0 || !has_keyboard_keys(fd)) {
            close(fd);
            continue;
        }

        fds[nfds].fd = fd;
        fds[nfds].events = POLLIN;
        nfds++;
    }
    closedir(dir);

    int64_t pause_start_ms = 0;

    while (atomic_load(&lo->running)) {
        int ret = poll(fds, nfds, 50);
        if (ret <= 0) continue;

        for (int i = 0; i < nfds; i++) {
            if (!(fds[i].revents & POLLIN)) continue;

            struct input_event ev;
            while (read(fds[i].fd, &ev, sizeof(ev)) == sizeof(ev)) {
                if (ev.type != EV_KEY || ev.value != 1) continue;

                // R always requests restart, including while paused.
                // R triggers a restart regardless of whether playing or paused
                if (ev.code == KEY_R) {
                    printf("\n[Restart] R pressed! Resetting for first note...\n");
                    fflush(stdout);
                    atomic_store(&lo->restart, 1);
                    atomic_store(&lo->paused, 0);
                    break;
                }

                if (ev.code == KEY_Q) {
                    printf("\n[Quit] Stopping playback.\n");
                    fflush(stdout);
                    atomic_store(&lo->running, 0);
                    break;
                }

                int is_paused = atomic_load(&lo->paused);

                if (!is_paused) {
                    if (ev.code == KEY_LEFT) {
                        int updated = atomic_fetch_sub(&lo->offset_ms, lo->step_ms) - lo->step_ms;
                        printf("\r[Offset] %+d ms (earlier)               ", updated);
                        fflush(stdout);
                    } else if (ev.code == KEY_RIGHT) {
                        int updated = atomic_fetch_add(&lo->offset_ms, lo->step_ms) + lo->step_ms;
                        printf("\r[Offset] %+d ms (later)                 ", updated);
                        fflush(stdout);
                    } else if (ev.code == KEY_ESC) {
                        pause_start_ms = now_monotonic_ms();
                        atomic_store(&lo->paused, 1);
                        printf("\n[Paused] Press D/F to resume, R to restart, or Q to quit...\n");
                        fflush(stdout);
                    }
                } else {
                    if (ev.code == KEY_D || ev.code == KEY_F) {
                        int64_t elapsed = now_monotonic_ms() - pause_start_ms;
                        atomic_fetch_add(&lo->pause_accum_ms, elapsed);
                        atomic_store(&lo->paused, 0);
                        printf("[Resumed] Triggered with %c (+%lld ms pause)\n",
                               ev.code == KEY_D ? 'D' : 'F', (long long)elapsed);
                        fflush(stdout);
                    }
                }
            }
        }
    }

    for (int i = 0; i < nfds; i++) {
        close(fds[i].fd);
    }
    return NULL;
}

/* Initialize every atomic state field and set the arrow-key adjustment step. */
void offset_init(LiveOffset *lo, int initial_offset_ms, int step_ms) {
    if (!lo) return;
    atomic_init(&lo->offset_ms, initial_offset_ms);
    atomic_init(&lo->running, 1);
    atomic_init(&lo->paused, 0);
    atomic_init(&lo->restart, 0);
    atomic_init(&lo->pause_accum_ms, 0);
    lo->step_ms = step_ms > 0 ? step_ms : 5;
    lo->thread_active = 0;
}

/* Reset one song run while preserving the persistent offset. */
void offset_reset_run_state(LiveOffset *lo) {
    if (!lo) return;
    atomic_store(&lo->paused, 0);
    atomic_store(&lo->restart, 0);
    atomic_store(&lo->pause_accum_ms, 0);
}

/* Start the background physical-keyboard listener thread. */
int offset_start_listener(LiveOffset *lo) {
    if (!lo) return -1;
    if (pthread_create(&lo->thread, NULL, listener_worker, lo) != 0) {
        return -1;
    }
    lo->thread_active = 1;
    return 0;
}

int offset_get(const LiveOffset *lo) {
    return lo ? atomic_load(&lo->offset_ms) : 0;
}

int offset_is_running(const LiveOffset *lo) {
    return lo ? atomic_load(&lo->running) : 0;
}

int offset_is_paused(const LiveOffset *lo) {
    return lo ? atomic_load(&lo->paused) : 0;
}

int offset_is_restart(const LiveOffset *lo) {
    return lo ? atomic_load(&lo->restart) : 0;
}

int64_t offset_get_pause_accum(const LiveOffset *lo) {
    return lo ? atomic_load(&lo->pause_accum_ms) : 0;
}

/* Request worker shutdown and join the thread before continuing. */
void offset_stop(LiveOffset *lo) {
    if (!lo) return;
    atomic_store(&lo->running, 0);
    if (lo->thread_active) {
        pthread_join(lo->thread, NULL);
        lo->thread_active = 0;
    }
}

