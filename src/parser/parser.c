/* osu! beatmap text parser for metadata, timing points, and hit objects. */
#include "parser.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Trim whitespace in place and return a pointer to the remaining text. */
static void trim(char **str) {
    while (isspace((unsigned char)**str)) (*str)++;
    char *end = *str + strlen(*str);
    while (end > *str && isspace((unsigned char)*(end - 1))) end--;
    *end = '\0';
}

/* Grow the timing-point array dynamically, doubling its capacity when full. */
static void add_timing_point(OsuBeatmap *map, TimingPoint tp) {
    if (map->timing_count >= map->timing_capacity) {
        size_t new_cap = map->timing_capacity == 0 ? 64 : map->timing_capacity * 2;
        TimingPoint *tmp = realloc(map->timing_points, new_cap * sizeof(TimingPoint));
        if (!tmp) return;
        map->timing_points = tmp;
        map->timing_capacity = new_cap;
    }
    map->timing_points[map->timing_count++] = tp;
}

/* Grow the hit-object array dynamically, doubling its capacity when full. */
static void add_hit_object(OsuBeatmap *map, HitObject obj) {
    if (map->object_count >= map->object_capacity) {
        size_t new_cap = map->object_capacity == 0 ? 256 : map->object_capacity * 2;
        HitObject *tmp = realloc(map->hit_objects, new_cap * sizeof(HitObject));
        if (!tmp) return;
        map->hit_objects = tmp;
        map->object_capacity = new_cap;
    }
    map->hit_objects[map->object_count++] = obj;
}

/* Split a key:value line and trim both resulting strings. */
static void parse_key_value(char *line, char **key, char **val) {
    char *colon = strchr(line, ':');
    if (!colon) {
        *key = NULL;
        *val = NULL;
        return;
    }
    *colon = '\0';
    *key = line;
    *val = colon + 1;
    trim(key);
    trim(val);
}

/* Find the beat length and inherited slider velocity active at a given time. */
static void get_timing_at(const OsuBeatmap *map, double time, double *out_beat_length, double *out_sv) {
    double beat_length = 500.0; // Default 120 BPM fallback
    double sv = 1.0;

    for (size_t i = 0; i < map->timing_count; i++) {
        const TimingPoint *tp = &map->timing_points[i];
        if (tp->time <= time + 1.0) {
            if (tp->uninherited) {
                beat_length = tp->beat_length;
                sv = 1.0;
            } else if (tp->beat_length < 0) {
                sv = -100.0 / tp->beat_length;
            }
        } else {
            break;
        }
    }

    *out_beat_length = beat_length;
    *out_sv = sv;
}

/* Parse the complete text file into an OsuBeatmap; section names track context. */
void parse_osu(char *buffer, OsuBeatmap *out_map) {
    memset(out_map, 0, sizeof(OsuBeatmap));
    out_map->slider_multiplier = 1.4;
    out_map->slider_tick_rate = 1.0;

    char section[64] = "";
    char *saveptr = NULL;
    char *line = strtok_r(buffer, "\r\n", &saveptr);

    while (line) {
        trim(&line);

        if (line[0] == '\0' || strncmp(line, "//", 2) == 0) {
            line = strtok_r(NULL, "\r\n", &saveptr);
            continue;
        }

        if (line[0] == '[') {
            char *end = strchr(line, ']');
            if (end) {
                *end = '\0';
                snprintf(section, sizeof(section), "%s", line + 1);
            }
        } else if (strcmp(section, "General") == 0) {
            char *key, *val;
            parse_key_value(line, &key, &val);
            if (key && val) {
                if (strcmp(key, "AudioFilename") == 0)
                    snprintf(out_map->audio_filename, sizeof(out_map->audio_filename), "%s", val);
                else if (strcmp(key, "Mode") == 0)
                    out_map->mode = atoi(val);
            }
        } else if (strcmp(section, "Metadata") == 0) {
            char *key, *val;
            parse_key_value(line, &key, &val);
            if (key && val) {
                if (strcmp(key, "Title") == 0)
                    snprintf(out_map->title, sizeof(out_map->title), "%s", val);
                else if (strcmp(key, "Artist") == 0)
                    snprintf(out_map->artist, sizeof(out_map->artist), "%s", val);
                else if (strcmp(key, "Creator") == 0)
                    snprintf(out_map->creator, sizeof(out_map->creator), "%s", val);
                else if (strcmp(key, "Version") == 0)
                    snprintf(out_map->version, sizeof(out_map->version), "%s", val);
            }
        } else if (strcmp(section, "Difficulty") == 0) {
            char *key, *val;
            parse_key_value(line, &key, &val);
            if (key && val) {
                if (strcmp(key, "HPDrainRate") == 0) out_map->hp_drain = atof(val);
                else if (strcmp(key, "CircleSize") == 0) out_map->circle_size = atof(val);
                else if (strcmp(key, "OverallDifficulty") == 0) out_map->overall_difficulty = atof(val);
                else if (strcmp(key, "ApproachRate") == 0) out_map->approach_rate = atof(val);
                else if (strcmp(key, "SliderMultiplier") == 0) out_map->slider_multiplier = atof(val);
                else if (strcmp(key, "SliderTickRate") == 0) out_map->slider_tick_rate = atof(val);
            }
        } else if (strcmp(section, "TimingPoints") == 0) {
            TimingPoint tp = {0};
            if (sscanf(line, "%lf,%lf,%d,%d,%d,%d,%d,%d",
                       &tp.time, &tp.beat_length, &tp.meter,
                       &tp.sample_set, &tp.sample_index, &tp.volume,
                       &tp.uninherited, &tp.effects) >= 2) {
                add_timing_point(out_map, tp);
            }
        } else if (strcmp(section, "HitObjects") == 0) {
            HitObject obj = {0};
            if (sscanf(line, "%d,%d,%d,%d,%d",
                       &obj.x, &obj.y, &obj.time, &obj.type, &obj.hit_sound) >= 4) {
                obj.end_time = obj.time;

                if (obj.type & 2) {
                    // Slider (bit 1 -> 2): x,y,time,type,hitSound,curveType|curvePoints,slides,length
                    char *p = line;
                    int commas = 0;
                    while (*p && commas < 6) {
                        if (*p == ',') commas++;
                        p++;
                    }
                    int slides = 1;
                    double pixel_length = 0.0;
                    if (commas == 6 && sscanf(p, "%d,%lf", &slides, &pixel_length) == 2) {
                        double beat_length = 500.0, sv = 1.0;
                        get_timing_at(out_map, (double)obj.time, &beat_length, &sv);

                        double velocity = out_map->slider_multiplier * 100.0 * sv;
                        if (velocity > 0.0) {
                            double duration = (pixel_length / velocity) * beat_length * slides;
                            obj.end_time = obj.time + (int)(duration + 0.5);
                        }
                    }
                } else if ((obj.type & 8) || (obj.type & 128)) {
                    // Spinner (bit 3 -> 8) or Mania Hold (bit 7 -> 128)
                    char *p = line;
                    int commas = 0;
                    while (*p && commas < 5) {
                        if (*p == ',') commas++;
                        p++;
                    }
                    if (commas == 5) {
                        obj.end_time = atoi(p);
                    }
                }

                add_hit_object(out_map, obj);
            }
        }

        line = strtok_r(NULL, "\r\n", &saveptr);
    }
}

/* Release parser-owned dynamic arrays and reset their counts. */
void free_osu_beatmap(OsuBeatmap *map) {
    if (!map) return;
    free(map->timing_points);
    free(map->hit_objects);
    map->timing_points = NULL;
    map->hit_objects = NULL;
    map->timing_count = 0;
    map->object_count = 0;
}

