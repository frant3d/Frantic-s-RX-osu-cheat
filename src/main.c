/* Main application: selects a lazer beatmap, parses it, waits for D/F, and runs the scheduler. */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <dirent.h>
#include <pwd.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "input.h"
#include "offset.h"
#include "parser.h"
#include "scheduler.h"
#include "trigger.h"

/* Safety limit for beatmap search results. */
#define MAX_MAPS 8192

/* One lazer .osu file and the metadata text shown in the selection menu. */
typedef struct {
    char filepath[1024];
    char display_name[512];
} LazerBeatmapEntry;

static VirtualKeyboard g_vkbd;
static LiveOffset g_offset;

/* Ctrl-C cleanup: release virtual keys/devices before terminating immediately. */
static void handle_sigint(int sig) {
    (void)sig;
    vkbd_destroy(&g_vkbd);
    _exit(0);
}

/* Case-insensitive substring search for the optional command-line query. */
static int strcasestr_match(const char *haystack, const char *needle) {
    if (!needle || needle[0] == '\0') return 1;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

/* Resolve the real user's home when the program is started through sudo. */
static const char *get_real_home(void) {
    const char *sudo_user = getenv("SUDO_USER");
    if (sudo_user) {
        struct passwd *pw = getpwnam(sudo_user);
        if (pw && pw->pw_dir) return pw->pw_dir;
    }
    const char *home = getenv("HOME");
    return home ? home : "/tmp";
}

/* Remove leading/trailing whitespace by shifting or terminating the string. */
static void trim_inplace(char *str) {
    char *start = str;
    while (isspace((unsigned char)*start)) start++;
    if (start != str) memmove(str, start, strlen(start) + 1);

    size_t len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) {
        str[--len] = '\0';
    }
}

/* Read a lazer .osu file and extract Artist, Title, and difficulty name. */
static int inspect_lazer_osu_file(const char *filepath, char *out_display, size_t display_size) {
    FILE *f = fopen(filepath, "rb");
    if (!f) return 0;

    char header[32] = {0};
    if (fread(header, 1, 20, f) < 17 || strncmp(header, "osu file format v", 17) != 0) {
        fclose(f);
        return 0;
    }

    rewind(f);

    char artist[160] = "Unknown";
    char title[160] = "Unknown";
    char version[160] = "Normal";
    int in_metadata = 0;
    int got_fields = 0;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        trim_inplace(line);
        if (line[0] == '[') {
            if (strcmp(line, "[Metadata]") == 0) {
                in_metadata = 1;
            } else if (in_metadata) {
                break;
            }
            continue;
        }

        if (in_metadata) {
            char *colon = strchr(line, ':');
            if (!colon) continue;
            *colon = '\0';
            char *key = line;
            char *val = colon + 1;
            trim_inplace(key);
            trim_inplace(val);

            if (strcmp(key, "Artist") == 0) {
                snprintf(artist, sizeof(artist), "%s", val);
                got_fields |= 1;
            } else if (strcmp(key, "Title") == 0) {
                snprintf(title, sizeof(title), "%s", val);
                got_fields |= 2;
            } else if (strcmp(key, "Version") == 0) {
                snprintf(version, sizeof(version), "%s", val);
                got_fields |= 4;
            }

            if (got_fields == 7) break;
        }
    }

    fclose(f);
    snprintf(out_display, display_size, "%s - %s [%s]", artist, title, version);
    return 1;
}

/* Recursively scan lazer's files directory and collect query matches. */
static void scan_lazer_files(const char *dir_path, const char *query,
                             LazerBeatmapEntry *entries, size_t *count) {
    if (*count >= MAX_MAPS) return;

    DIR *dir = opendir(dir_path);
    if (!dir) return;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && *count < MAX_MAPS) {
        if (entry->d_name[0] == '.') continue;

        char full_path[1024];
        snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, entry->d_name);

        struct stat st;
        if (stat(full_path, &st) != 0) continue;

        if (S_ISDIR(st.st_mode)) {
            scan_lazer_files(full_path, query, entries, count);
        } else if (S_ISREG(st.st_mode)) {
            char display[512];
            if (inspect_lazer_osu_file(full_path, display, sizeof(display))) {
                if (strcasestr_match(display, query)) {
                    snprintf(entries[*count].filepath, sizeof(entries[*count].filepath), "%s", full_path);
                    snprintf(entries[*count].display_name, sizeof(entries[*count].display_name), "%s", display);
                    (*count)++;
                }
            }
        }
    }
    closedir(dir);
}

/* Load the selected beatmap as one NUL-terminated in-memory buffer. */
static char *read_file_to_buffer(const char *filepath) {
    FILE *f = fopen(filepath, "rb");
    if (!f) return NULL;

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (sz <= 0) {
        fclose(f);
        return NULL;
    }

    char *buf = malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }

    size_t read_bytes = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[read_bytes] = '\0';
    return buf;
}

/* Bridge scheduler press events to the virtual D/F keyboard. */
static void handle_press(int key_index, int timestamp_ms, void *user_data) {
    (void)timestamp_ms;
    VirtualKeyboard *vkbd = (VirtualKeyboard *)user_data;
    vkbd_send_key(vkbd, key_index, 1);
}

static void handle_release(int key_index, int timestamp_ms, void *user_data) {
    (void)timestamp_ms;
    VirtualKeyboard *vkbd = (VirtualKeyboard *)user_data;
    vkbd_send_key(vkbd, key_index, 0);
}

/* Program entry point: search, select, initialize devices, and coordinate the main loop. */
int main(int argc, char **argv) {
    // Arguments: optional search query, followed by optional initial millisecond offset.
    const char *query = (argc >= 2) ? argv[1] : "";
    int initial_offset = (argc >= 3) ? atoi(argv[2]) : -40;

    // Prefer OSU_FILES_DIR; otherwise use osu!lazer's standard user-data location.
    char lazer_files_dir[512];
    const char *env_dir = getenv("OSU_FILES_DIR");
    if (env_dir && access(env_dir, R_OK) == 0) {
        snprintf(lazer_files_dir, sizeof(lazer_files_dir), "%s", env_dir);
    } else {
        snprintf(lazer_files_dir, sizeof(lazer_files_dir), "%s/.local/share/osu/files", get_real_home());
    }

    LazerBeatmapEntry *entries = malloc(MAX_MAPS * sizeof(LazerBeatmapEntry));
    if (!entries) return 1;

    size_t count = 0;
    printf("Scanning osu!lazer library (%s)...\n", lazer_files_dir);
    scan_lazer_files(lazer_files_dir, query, entries, &count);

    if (count == 0) {
        fprintf(stderr, "No matching beatmaps found.\n");
        free(entries);
        return 1;
    }

    for (size_t i = 0; i < count; i++) {
        printf("[%zu] %s\n", i, entries[i].display_name);
    }

    size_t choice = 0;
    printf("\nSelect beatmap [0-%zu]: ", count - 1);
    if (scanf("%zu", &choice) != 1 || choice >= count) {
        fprintf(stderr, "Invalid selection.\n");
        free(entries);
        return 1;
    }

    char *buffer = read_file_to_buffer(entries[choice].filepath);
    free(entries);

    if (!buffer) {
        fprintf(stderr, "Failed to read beatmap file.\n");
        return 1;
    }

    // Parse text into timing points and hit objects used by the scheduler.
    OsuBeatmap map;
    parse_osu(buffer, &map);
    free(buffer);

    if (vkbd_init(&g_vkbd) != 0) {
        fprintf(stderr, "Failed to initialize /dev/uinput (run with sudo).\n");
        free_osu_beatmap(&map);
        return 1;
    }
    signal(SIGINT, handle_sigint);

    offset_init(&g_offset, initial_offset, 5);

    printf("\nLoaded: [%s] %s - %s\n", map.version, map.artist, map.title);
    printf("Controls: LEFT (-5ms), RIGHT (+5ms), ESC (pause), R (restart), Q (quit)\n");

    // Each iteration waits for D/F, runs one song, and may restart or quit.
    while (offset_is_running(&g_offset)) {
        offset_reset_run_state(&g_offset);

        printf("\n[Offset: %+d ms] Switch to osu!lazer and tap D or F on the first note...\n",
               offset_get(&g_offset));
        fflush(stdout);

        int first_key = wait_for_df_trigger();
        if (first_key < 0) {
            break;
        }

        printf("Triggered with %c! Running scheduler...\n", first_key == 0 ? 'D' : 'F');
        offset_start_listener(&g_offset);

        SchedulerConfig cfg = {
            .tap_duration_ms = 35,
            .live_offset = &g_offset,
            .start_index = 1,
            .initial_key = (first_key + 1) % 2,
            .on_press = handle_press,
            .on_release = handle_release,
            .user_data = &g_vkbd
        };

        run_beatmap_scheduler(&map, &cfg);
        offset_stop(&g_offset);

        if (!offset_is_restart(&g_offset)) {
            break;
        }
        atomic_store(&g_offset.running, 1);
    }

    vkbd_destroy(&g_vkbd);
    free_osu_beatmap(&map);
    printf("\nFinished.\n");
    return 0;
}

