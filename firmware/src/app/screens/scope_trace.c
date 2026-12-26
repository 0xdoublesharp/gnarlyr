#include "scope_trace.h"

#include "neon_art.h"

enum {
    SCOPE_RATE_STEP = 10000,
    SCOPE_DELAY = 9,
    SCOPE_DELAY_SCALE = 10000,
    SCOPE_FLOOR = 8192,
    SCOPE_RELEASE = 8,
    SCOPE_OLD_STEP = 2,
    SCOPE_SLOW = BOARD_COMPACT_DISPLAY ? 6 : 12,
    SCOPE_FAST = BOARD_COMPACT_DISPLAY ? 16 : 32,
    SCOPE_SPEEDS = 3,
    SCOPE_MARGIN = 2,
    SCOPE_POINTS_PER_SERVICE = 8,
    SCOPE_LINES_PER_SERVICE = 64
};

typedef struct ScopeBeam {
    Color inks[SCOPE_SPEEDS];
    int reach;
    int top;
    int bottom;
} ScopeBeam;

typedef struct ScopeGroup {
    const uint8_t (*points)[2];
    int first;
    int last;
    int step;
} ScopeGroup;

__attribute__((noinline)) static int axis(int32_t value, int half, uint32_t level)
{
    int32_t linear = value * half / (int32_t)level;
    int32_t magnitude = linear < 0 ? -linear : linear;
    int32_t knee = half * 3 / 4;
    int32_t room = half - knee;
    int32_t over = magnitude - knee;
    if (over > 0) {
        magnitude = knee + over * room / (over + room);
    }
    return (int)(linear < 0 ? -magnitude : magnitude);
}

static int32_t sample_at(const AudioVisualBuffer *buffer, uint32_t frame, int channel)
{
    return (int32_t)buffer->words[frame % buffer->frames * 2 + (uint32_t)channel] >> 16;
}

static int32_t mean_at(const AudioVisualBuffer *buffer, uint32_t frame, uint32_t stride,
                       int channel)
{
    int32_t sum = 0;
    for (uint32_t step = 0; step < stride; step++) {
        sum += sample_at(buffer, frame + step, channel);
    }
    return sum / (int32_t)stride;
}

static int32_t magnitude_of(int32_t value)
{
    return value < 0 ? -value : value;
}

static uint32_t follow(uint32_t level, const AudioVisualBuffer *buffer, uint32_t stride,
                       uint32_t count)
{
    uint32_t sum = 0;
    for (uint32_t point = 0; point < count * 2; point++) {
        sum += (uint32_t)magnitude_of(
            sample_at(buffer, buffer->first + point / 2 * stride, (int)(point & 1)));
        if (point % SCOPE_LINES_PER_SERVICE == 0) {
            audio_visual_service();
        }
    }
    uint32_t target = sum * 3 / 2 / (count + 1);
    target = target > SCOPE_FLOOR ? target : SCOPE_FLOOR;
    return target > level ? target : level - (level - target) / SCOPE_RELEASE;
}

static void find_reach(ScopeTrails *trails, int trail, uint32_t count)
{
    for (uint32_t point = 0; point < count; point++) {
        uint8_t y = trails->points[trail][point][1];
        uint8_t *reach = trails->reach[trail][point / SCOPE_GROUP];
        bool first = point % SCOPE_GROUP == 0;
        reach[0] = first || y < reach[0] ? y : reach[0];
        reach[1] = first || y > reach[1] ? y : reach[1];
        if (first && point > 0) {
            uint8_t *last = reach - 2;
            last[0] = y < last[0] ? y : last[0];
            last[1] = y > last[1] ? y : last[1];
        }
    }
    audio_visual_service();
}

void scope_trace_capture(ScopeTrails *trails, Rect face, AudioVisualBuffer buffer)
{
    int head = (trails->head + 1) % SCOPE_TRAILS;
    uint32_t stride = buffer.rate / SCOPE_RATE_STEP + 1;
    uint32_t lag = buffer.rate * SCOPE_DELAY / SCOPE_DELAY_SCALE;
    uint32_t count = buffer.count < buffer.frames ? buffer.count : buffer.frames;
    count = count > lag ? (count - lag) / stride : 0;
    count = count < SCOPE_POINTS ? count : SCOPE_POINTS;
    uint32_t level = trails->level = follow(trails->level, &buffer, stride, count);
    for (uint32_t point = 0; point < count; point++) {
        uint32_t at = buffer.first + point * stride;
        int x = axis(mean_at(&buffer, at + lag, stride, 0), face.width / 2 - SCOPE_MARGIN, level);
        int y = axis(mean_at(&buffer, at, stride, 1), face.height / 2 - SCOPE_MARGIN, level);
        trails->points[head][point][0] = (uint8_t)(face.width / 2 + x);
        trails->points[head][point][1] = (uint8_t)(face.height / 2 - y);
        if (point % SCOPE_POINTS_PER_SERVICE == 0) {
            audio_visual_service();
        }
    }
    find_reach(trails, head, count);
    trails->counts[head] = (uint8_t)count;
    trails->head = (uint8_t)head;
}

static void stereo_points(ScopeTrails *trails, const AudioVisualBuffer *buffer, Rect face,
                          uint32_t count)
{
    uint8_t (*points)[2] = trails->points[trails->head];
    int half = face.height / 4;
    uint32_t stride = buffer->rate / SCOPE_RATE_STEP + 1;
    for (uint32_t i = 0; i < count; i++) {
        int x = (int)i * (face.width - 2 * SCOPE_MARGIN - 1) / (int)(count - 1);
        for (int channel = 0; channel < 2; channel++) {
            uint32_t at = i + (uint32_t)channel * count;
            int sample = mean_at(buffer, buffer->first + i * stride, stride, channel);
            int y = axis(sample, half - SCOPE_MARGIN, trails->level);
            points[at][0] = (uint8_t)(SCOPE_MARGIN + x);
            points[at][1] = (uint8_t)((2 * channel + 1) * half - y);
        }
        if (i % SCOPE_POINTS_PER_SERVICE == 0) {
            audio_visual_service();
        }
    }
}

void scope_trace_stereo(ScopeTrails *trails, Rect face, AudioVisualBuffer buffer)
{
    int head = (trails->head + 1) % SCOPE_TRAILS;
    uint32_t stride = buffer.rate / SCOPE_RATE_STEP + 1;
    uint32_t count = (buffer.count < buffer.frames ? buffer.count : buffer.frames) / stride;
    count = count < SCOPE_POINTS / 2 ? count : SCOPE_POINTS / 2;
    count = count < 2 ? 0 : count;
    trails->level = follow(trails->level, &buffer, stride, count);
    trails->head = (uint8_t)head;
    stereo_points(trails, &buffer, face, count);
    find_reach(trails, head, count * 2);
    trails->counts[head] = (uint8_t)(count * 2);
}

bool scope_trace_settled(const ScopeTrails *trails)
{
    uint32_t count = 0;
    for (int index = 0; index < SCOPE_TRAILS; index++) {
        count |= trails->counts[index];
    }
    return count == 0;
}

static int speed_of(const uint8_t *from, const uint8_t *to, const ScopeBeam *beam)
{
    int low = from[1] < to[1] ? from[1] : to[1];
    if ((from[1] ^ to[1] ^ low) < beam->top || low > beam->bottom) {
        return SCOPE_SPEEDS;
    }
    int distance = (from[0] > to[0] ? from[0] - to[0] : to[0] - from[0]) +
                   (from[1] > to[1] ? from[1] - to[1] : to[1] - from[1]);
    return distance <= SCOPE_SLOW ? 0 : distance <= SCOPE_FAST ? 1 : 2;
}

static void trace_group(const ScopeArt *art, Canvas *canvas, const ScopeGroup *group,
                        const ScopeBeam *beam)
{
    for (int point = group->first + group->step; point <= group->last; point += group->step) {
        if (point - group->first == SCOPE_GROUP / 2) {
            audio_visual_service();
        }
        const uint8_t *from = group->points[point - group->step];
        const uint8_t *to = group->points[point];
        if (art->stereo && from[1] < art->face.height / 2 && to[1] >= art->face.height / 2) {
            continue;
        }
        int speed = speed_of(from, to, beam);
        if (speed < beam->reach) {
            Color ink = beam->inks[speed];
            neon_art_stroke(canvas, (Point){art->face.x + from[0], art->face.y + from[1]},
                            (Point){art->face.x + to[0], art->face.y + to[1]}, (NeonInk){ink, ink});
        }
    }
}

static void trace(const ScopeArt *art, Canvas *canvas, int age, const ScopeBeam *beam)
{
    int index = (art->trails->head + SCOPE_TRAILS - age) % SCOPE_TRAILS;
    int end = art->trails->counts[index] - 1;
    for (int first = 0; first < end; first += SCOPE_GROUP) {
        const uint8_t *reach = art->trails->reach[index][first / SCOPE_GROUP];
        if (reach[1] < beam->top || reach[0] > beam->bottom) {
            continue;
        }
        int last = first + SCOPE_GROUP < end ? first + SCOPE_GROUP : end;
        ScopeGroup group = {art->trails->points[index], first, last, age == 0 ? 1 : SCOPE_OLD_STEP};
        trace_group(art, canvas, &group, beam);
        audio_visual_service();
    }
}

static const uint8_t SCOPE_AGES[SCOPE_TRAILS] = {16, 9, 5};
static const uint8_t SCOPE_BRIGHTS[SCOPE_SPEEDS] = {15, 9, 4};

void scope_trace_draw(const ScopeArt *art, Canvas *canvas)
{
    for (int age = SCOPE_TRAILS - 1; age >= 0; age--) {
        ScopeBeam beam = {{0}, 0, canvas->clip.y - art->face.y - 1, 0};
        beam.bottom = beam.top + canvas->clip.height + 2;
        for (int speed = 0; speed < SCOPE_SPEEDS; speed++) {
            int light = SCOPE_AGES[age] * SCOPE_BRIGHTS[speed] / 16;
            beam.inks[speed] = color_blend(art->glass, art->phosphor, (uint8_t)light);
            beam.reach += light > 2 ? 1 : 0;
        }
        if (age == 0) {
            beam.inks[0] = art->hot;
        }
        trace(art, canvas, age, &beam);
    }
}
