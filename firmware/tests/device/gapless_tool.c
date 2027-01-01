#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gapless_player.h"

static GaplessResult result;

static bool take_option(GaplessSession *session, const char *name, const char *value)
{
    static const HalAudioEqualizer CURVE = {.band_hz = {60, 1000, 8000},
                                            .gain_half_db = {8, -6, 6},
                                            .band_count = 3,
                                            .pre_gain = 45000};
    uint32_t number = (uint32_t)strtoul(value, NULL, 10);
    if (strcmp(name, "--offset") == 0) {
        session->offset_ms = number;
    } else if (strcmp(name, "--queue") == 0) {
        session->queue_after = number;
    } else if (strcmp(name, "--step") == 0) {
        session->dma_step = number;
    } else if (strcmp(name, "--speed") == 0) {
        session->speed = (uint16_t)number;
    } else if (strcmp(name, "--eq") == 0) {
        session->curve = number != 0 ? &CURVE : NULL;
    } else {
        return false;
    }
    return true;
}

static void add_track(GaplessSession *session, char *argument)
{
    char *gain = strrchr(argument, '@');
    GaplessTrack *track = &session->tracks[session->count++];
    track->replay_gain = gain != NULL ? (uint32_t)strtoul(gain + 1, NULL, 10) : 0;
    if (gain != NULL) {
        *gain = '\0';
    }
    track->path = argument;
}

static void report(void)
{
    printf("{\"frames\": %u, \"failed\": %s, \"reclocks\": %u, \"restarts\": %u, "
           "\"underruns\": %u, \"joins\": [",
           result.count, result.failed ? "true" : "false", result.reclocks, result.restarts,
           result.underruns);
    for (uint32_t index = 0; index < result.join_count; index++) {
        printf("%s%u", index == 0 ? "" : ", ", result.joins[index]);
    }
    printf("]}\n");
}

int main(int argc, char **argv)
{
    GaplessSession session = {.dma_step = 441};
    for (int index = 2; index < argc; index++) {
        if (strncmp(argv[index], "--", 2) != 0) {
            add_track(&session, argv[index]);
        } else if (index + 1 >= argc || !take_option(&session, argv[index], argv[index + 1])) {
            return 2;
        } else {
            index++;
        }
    }
    if (session.count == 0) {
        return 2;
    }
    gapless_play(&session, &result);
    FILE *output = fopen(argv[1], "wb");
    bool written = output != NULL && fwrite(result.frames, sizeof result.frames[0], result.count,
                                            output) == result.count;
    written = output != NULL && fclose(output) == 0 && written;
    report();
    return written ? 0 : 1;
}
