#ifndef PARSER_H
#define PARSER_H

#include <stddef.h>

/* One timing-point row: inherited BPM or inherited slider-velocity data. */
typedef struct {
    double time;
    double beat_length;
    int meter;
    int sample_set;
    int sample_index;
    int volume;
    int uninherited;
    int effects;
} TimingPoint;

/* One hit object: circular/slider/spinner/hold position and timeline fields. */
typedef struct {
    int x;
    int y;
    int time;
    int type;
    int hit_sound;
    int end_time; // Used for spinners and mania hold notes
} HitObject;

/* Complete parsed beatmap used by the main program and scheduler. */
typedef struct {
    // [General]
    char audio_filename[256];
    int mode; // 0 = osu!, 1 = taiko, 2 = catch, 3 = mania

    // [Metadata]
    char title[256];
    char artist[256];
    char creator[256];
    char version[256];

    // [Difficulty]
    double hp_drain;
    double circle_size;
    double overall_difficulty;
    double approach_rate;
    double slider_multiplier;
    double slider_tick_rate;

    // [TimingPoints]
    TimingPoint *timing_points;
    size_t timing_count;
    size_t timing_capacity;

    // [HitObjects]
    HitObject *hit_objects;
    size_t object_count;
    size_t object_capacity;
} OsuBeatmap;

void parse_osu(char *buffer, OsuBeatmap *out_map);

void free_osu_beatmap(OsuBeatmap *map);

#endif

