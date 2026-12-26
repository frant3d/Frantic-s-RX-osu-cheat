/* Physical-keyboard trigger: finds D/F devices and waits for the initial key. */
#include "trigger.h"
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* Limit the number of monitored physical keyboard devices. */
#define MAX_KEYBOARDS 32
#define BITS_PER_LONG (sizeof(long) * 8)
#define NBITS(x) ((((x) - 1) / BITS_PER_LONG) + 1)
#define TEST_BIT(bit, array) ((array[(bit) / BITS_PER_LONG] >> ((bit) % BITS_PER_LONG)) & 1)

/* Identify a real keyboard-like device that exposes D and F key codes. */
static int has_df_keys(int fd) {
    unsigned long evbit[NBITS(EV_MAX)] = {0};
    unsigned long keybit[NBITS(KEY_MAX)] = {0};

    if (ioctl(fd, EVIOCGBIT(0, sizeof(evbit)), evbit) < 0) return 0;
    if (!TEST_BIT(EV_KEY, evbit)) return 0;

    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybit)), keybit) < 0) return 0;
    return TEST_BIT(KEY_D, keybit) && TEST_BIT(KEY_F, keybit);
}

/* Poll physical keyboards until D or F is initially pressed, not released/repeated. */
int wait_for_df_trigger(void) {
    DIR *dir = opendir("/dev/input");
    if (!dir) {
        perror("opendir /dev/input");
        return -1;
    }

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

        // Ignore the synthetic uinput keyboard and devices without D/F support.
        // Ignore our own virtual uinput device
        if (strcmp(name, "osu-virtual-kb") == 0 || !has_df_keys(fd)) {
            close(fd);
            continue;
        }

        fds[nfds].fd = fd;
        fds[nfds].events = POLLIN;
        nfds++;
    }
    closedir(dir);

    if (nfds == 0) {
        fprintf(stderr, "No readable keyboard devices found in /dev/input/ (run with sudo).\n");
        return -1;
    }

    int triggered_key = -1;
    while (triggered_key == -1) {
        int ret = poll(fds, nfds, -1);
        if (ret < 0) break;

        for (int i = 0; i < nfds; i++) {
            if (!(fds[i].revents & POLLIN)) continue;

            struct input_event ev;
            while (read(fds[i].fd, &ev, sizeof(ev)) == sizeof(ev)) {
                // value == 1 means initial key press (not repeat or release)
                if (ev.type == EV_KEY && ev.value == 1) {
                    if (ev.code == KEY_D) {
                        triggered_key = 0;
                        break;
                    } else if (ev.code == KEY_F) {
                        triggered_key = 1;
                        break;
                    }
                }
            }
            if (triggered_key != -1) break;
        }
    }

    for (int i = 0; i < nfds; i++) {
        close(fds[i].fd);
    }

    return triggered_key;
}

