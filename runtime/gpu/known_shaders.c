#include "known_shaders.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "hash.h"
#include "shader_compiler.h"
#include "timing.h"
#include "water.h"

enum { VERTEX_PLACES = 1024, PIXEL_PLACES = 2048, PIPELINE_PLACES = 131072 };
enum { MOST_THREADS = 4, STACK = 4 << 20, MOST_BYTES = 2 << 20 };

typedef enum { NOT_MADE, BEING_MADE, MADE } Stage;

/* A place in one of the tables begins with this. */
typedef struct {
    uint64_t hash;
    Stage stage;
} Place;

typedef struct {
    Place place;
    VertexShader about;
    uint32_t length, kind, (*program)[4];
    SDL_GPUShader *shader;
    int kept;                           /* is in the file */
} Vertex;

typedef struct {
    Place place;
    PixelState state;
    SDL_GPUShader *shader;
    int kept;
} Pixel;

typedef struct {
    Place place;
    uint64_t vertex, pixel;             /* 0 for one of the renderer's own */
    PipelineState state;
    SDL_GPUGraphicsPipeline *pipeline;
    int asked;                          /* the threads were told */
    int used;                           /* the game drew with it, on the one with one sample */
} Pipeline;

/* The places are taken one after the other. Which one a hash has is in twice as many slots, counted from 1, and 0 for none. */
typedef struct { void *places; uint32_t each, size, count, *slots; } Table;

static Vertex vertex_places[VERTEX_PLACES];
static Pixel pixel_places[PIXEL_PLACES];
static Pipeline pipeline_places[PIPELINE_PLACES];
static uint32_t vertex_slots[2 * VERTEX_PLACES], pixel_slots[2 * PIXEL_PLACES], pipeline_slots[2 * PIPELINE_PLACES];
static Table vertices = { vertex_places, sizeof(Vertex), VERTEX_PLACES, 0, vertex_slots }, pixels = { pixel_places, sizeof(Pixel), PIXEL_PLACES, 0, pixel_slots },
             pipelines = { pipeline_places, sizeof(Pipeline), PIPELINE_PLACES, 0, pipeline_slots };
static SDL_GPUDevice *device;
static SDL_Mutex *lock;
static SDL_Condition *changed;

/* What the threads are to make, as places of `pipelines`. The game's own wishes go before what is made ahead. */
static uint32_t soon[PIPELINE_PLACES], later[PIPELINE_PLACES];
static uint32_t soon_count, soon_done, later_count, later_done, working;

/* The pipelines of the game, each once whatever its samples, for when those change. The first `games_queued` are in `later`
 * with `ahead_samples`, and the first `later_needed` there are what the game has used. */
static uint32_t games[PIPELINE_PLACES], games_count, games_queued, later_needed;
/* The game waits before it begins for the first `games_awaited`, the first `later_awaited` in `later`. */
static uint32_t games_awaited, later_awaited;
static SDL_GPUSampleCount ahead_samples = (SDL_GPUSampleCount)-1;
static uint64_t ahead_since;
static int ahead_told;

typedef enum { RECORD_VERTEX, RECORD_PIXEL, RECORD_PIPELINE, RECORDS } RecordKind;

typedef struct { char name[8]; uint32_t pixel_bytes, pipeline_bytes; } Header;
typedef struct { uint32_t kind, bytes; } Record;
typedef struct { uint32_t kind, program[VERTEX_PROGRAM_SLOTS][4]; } VertexRecord;
typedef struct { uint64_t vertex, pixel; PipelineState state; } PipelineRecord;    /* without its shaders */

static const Header header = { "HTSHADE3", sizeof(PixelState), sizeof(PipelineState) };
static FILE *file;

/* Called with the lock held. */
static void keep(RecordKind kind, const void *data, size_t bytes)
{
    const Record record = { kind, (uint32_t)bytes };

    if (!file)
        return;
    fwrite(&record, sizeof record, 1, file);
    fwrite(data, bytes, 1, file);
    fflush(file);
}

static Place *place_at(const Table *table, uint32_t slot)
{
    return (Place *)((uint8_t *)table->places + (size_t)(slot - 1) * table->each);
}

static uint32_t *slot_of(const Table *table, uint64_t hash)
{
    uint32_t at = (uint32_t)(hash >> 8) % (2 * table->size);

    while (table->slots[at] && place_at(table, table->slots[at])->hash != hash)
        at = (at + 1) % (2 * table->size);
    return &table->slots[at];
}

/* The place of a hash, one that is all 0 when it is not there. Called with the lock held. */
static Place *find(const Table *table, uint64_t hash)
{
    static union { Vertex vertex; Pixel pixel; Pipeline pipeline; } nobody;
    const uint32_t slot = *slot_of(table, hash);

    return slot ? place_at(table, slot) : &nobody.vertex.place;
}

/* The same, which makes one. */
static void *place_of(Table *table, uint64_t hash, int *is_new)
{
    uint32_t *slot = slot_of(table, hash);

    *is_new = !*slot;
    if (*is_new) {
        if (table->count == table->size) {
            fprintf(stderr, "[GPU] more than %u different shaders or pipelines\n", table->size);
            abort();
        }
        *slot = ++table->count;
        place_at(table, *slot)->hash = hash;
    }
    return place_at(table, *slot);
}

/* 1 when the caller has to make it and say so with made(); else it is there. */
static int claim(Place *place)
{
    int mine;

    SDL_LockMutex(lock);
    mine = place->stage == NOT_MADE;
    if (mine)
        place->stage = BEING_MADE;
    while (!mine && place->stage != MADE)
        SDL_WaitCondition(changed, lock);
    SDL_UnlockMutex(lock);
    return mine;
}

static void made(Place *place)
{
    SDL_LockMutex(lock);
    place->stage = MADE;
    SDL_BroadcastCondition(changed);
    SDL_UnlockMutex(lock);
}

/* Names */

static Vertex *vertex_of(const uint32_t (*program)[4], uint32_t start, uint32_t length, int kind)
{
    const uint64_t hash = hash_bytes(program[start], 16ull * length, (uint64_t)kind) | 1;
    const size_t bytes = 16ull * length;
    Vertex *vertex;
    int is_new;

    SDL_LockMutex(lock);
    vertex = place_of(&vertices, hash, &is_new);
    if (is_new) {
        vertex->program = SDL_malloc(bytes);
        if (!vertex->program)
            abort();
        memcpy(vertex->program, program[start], bytes);
        vertex->length = length;
        vertex->kind = (uint32_t)kind;
        vertex->about = (VertexShader){ vertex_program_inputs(program, start) | (kind & VERTEX_SUNLIT ? 1u << 1 : 0) | (kind & VERTEX_PAINTED ? 1u << PAINT : 0), vertex_program_is_flat(program, start), hash };
    }
    SDL_UnlockMutex(lock);
    return vertex;
}

const VertexShader *known_vertex(const uint32_t (*program)[4], uint32_t start, uint32_t length, int kind)
{
    return &vertex_of(program, start, length, kind)->about;
}

static Pixel *pixel_of(const PixelState *state)
{
    const uint64_t hash = hash_bytes(state, sizeof *state, 0) | 1;
    Pixel *pixel;
    int is_new;

    SDL_LockMutex(lock);
    pixel = place_of(&pixels, hash, &is_new);
    if (is_new)
        pixel->state = *state;
    SDL_UnlockMutex(lock);
    return pixel;
}

uint64_t known_pixel(const PixelState *state)
{
    return pixel_of(state)->place.hash;
}

/* Making */

static SDL_GPUShader *make_vertex(uint64_t name)
{
    Vertex *vertex;

    SDL_LockMutex(lock);
    vertex = (Vertex *)find(&vertices, name);
    SDL_UnlockMutex(lock);
    if (vertex->place.hash != name)
        return NULL;
    if (claim(&vertex->place)) {
        Text source = { 0 };

        vertex_shader_write(&source, (const uint32_t (*)[4])vertex->program, 0, (int)vertex->kind);
        vertex->shader = shader_compile(device, SDL_GPU_SHADERSTAGE_VERTEX, source.start, 0, vertex->kind & VERTEX_MIRRORED ? 4 : vertex->kind & VERTEX_SUNLIT ? 3 : 2);
        text_free(&source);
        made(&vertex->place);
    }
    return vertex->shader;
}

static SDL_GPUShader *make_pixel(uint64_t name)
{
    Pixel *pixel;

    SDL_LockMutex(lock);
    pixel = (Pixel *)find(&pixels, name);
    SDL_UnlockMutex(lock);
    if (pixel->place.hash != name)
        return NULL;
    if (claim(&pixel->place)) {
        const int sunlit = (pixel->state.sun & SUN_SHINES) != 0;
        const bool water = pixel->state.sun == IS_WATER;
        const bool mirrors = (pixel->state.sun & MIRRORS) != 0;
        uint32_t samplers = water ? WATER_PICTURES - 1 : (sunlit ? 2 : 0) + (pixel->state.sun & LAMPS_SHINE ? 2 : 0) + (mirrors ? SHINE_PICTURES : 0);
        Text source = { 0 };

        /* The game's own. One too many here, and some drivers crash on the picture that is not there. */
        for (int i = 0; i < 4; i++)
            samplers += (uint32_t)pixel_stage_samples(pixel->state.stage_program, i);
        pixel_shader_write(&source, &pixel->state);
        pixel->shader = shader_compile(device, SDL_GPU_SHADERSTAGE_FRAGMENT, source.start, samplers, pixel->state.sun == SUN_SEES ? 0 : mirrors ? SHINE_DATA + 1u : 1u + (uint32_t)(sunlit || water) + (pixel->state.sun & LAMPS_SHINE ? 1 : 0));
        text_free(&source);
        made(&pixel->place);
    }
    return pixel->shader;
}

/* With one sample a pixel there is nothing to run for every one of them, and a shader that does is a little slower. */
static uint64_t simple(uint64_t name)
{
    PixelState state;
    int found;

    SDL_LockMutex(lock);
    found = find(&pixels, name)->hash == name;
    if (found)
        state = ((Pixel *)find(&pixels, name))->state;
    SDL_UnlockMutex(lock);
    if (!found || !state.every_sample)
        return name;
    state.every_sample = 0;
    return pixel_of(&state)->place.hash;
}

static void make(Pipeline *known)
{
    PipelineState state;

    if (!claim(&known->place))
        return;
    state = known->state;
    if (known->vertex) {
        state.vertex = make_vertex(known->vertex);
        state.pixel = make_pixel(state.samples == SDL_GPU_SAMPLECOUNT_1 ? simple(known->pixel) : known->pixel);
    }
    if (state.vertex && state.pixel)
        known->pipeline = pipeline_create(device, &state);
    made(&known->place);
}

/* One of the threads is as quick as the game, for what that waits for. HELPS are too, and only there for what is waited for. */
typedef enum { LAGS, KEEPS_UP, HELPS } Pace;

static int SDLCALL work(void *data)
{
    const Pace pace = (Pace)(intptr_t)data;

    if (pace == LAGS)
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    SDL_LockMutex(lock);
    for (;;) {
        const bool is_over = pace == HELPS && later_done >= later_awaited;
        Pipeline *next = is_over ? NULL : soon_done < soon_count ? &pipeline_places[soon[soon_done++]]
                       : later_done < later_count ? &pipeline_places[later[later_done++]] : NULL;

        if (!next && pace == HELPS) {
            SDL_UnlockMutex(lock);
            return 0;
        }
        if (!next) {
            SDL_WaitCondition(changed, lock);
            continue;
        }
        working++;
        SDL_UnlockMutex(lock);
        make(next);
        SDL_LockMutex(lock);
        if (!--working && later_count && later_done == later_count && !ahead_told) {
            ahead_told = 1;
            fprintf(stderr, "[GPU] %u pipelines of %u shaders made ahead in %.0f ms\n", later_count, vertices.count + pixels.count,
                    (double)(SDL_GetTicksNS() - ahead_since) / 1e6);
        }
        SDL_BroadcastCondition(changed);
    }
}

static void start_threads(int count, bool help)
{
    const SDL_PropertiesID properties = SDL_CreateProperties();

    SDL_SetPointerProperty(properties, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)work);
    SDL_SetStringProperty(properties, SDL_PROP_THREAD_CREATE_NAME_STRING, "shaders");
    SDL_SetNumberProperty(properties, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, STACK);
    for (int i = 0; i < count; i++) {
        SDL_Thread *thread;

        SDL_SetPointerProperty(properties, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, (void *)(intptr_t)(help ? HELPS : i ? LAGS : KEEPS_UP));
        thread = SDL_CreateThreadWithProperties(properties);

        if (!thread)
            fprintf(stderr, "[GPU] no thread to make shaders: %s\n", SDL_GetError());
        SDL_DetachThread(thread);
    }
    SDL_DestroyProperties(properties);
}

void known_hurry(void)
{
    start_threads(SDL_max(SDL_GetNumLogicalCPUCores() - 2, 1), true);
}

/* Pipelines */

static uint64_t name_of(uint64_t vertex, uint64_t pixel, const PipelineState *state)
{
    const uint64_t both[2] = { vertex, pixel };

    return hash_bytes(state, sizeof *state, hash_bytes(both, sizeof both, 0)) | 1;
}

/* With its two shaders, where the file does not have them. Called with the lock held. */
static void keep_pipeline(const PipelineRecord *record)
{
    Vertex *vertex = (Vertex *)find(&vertices, record->vertex);
    Pixel *pixel = (Pixel *)find(&pixels, record->pixel);

    if (!vertex->kept) {
        VertexRecord program = { .kind = vertex->kind };

        memcpy(program.program, vertex->program, 16ull * vertex->length);
        keep(RECORD_VERTEX, &program, sizeof program.kind + 16ull * vertex->length);
        vertex->kept = 1;
    }
    if (!pixel->kept)
        keep(RECORD_PIXEL, &pixel->state, sizeof pixel->state);
    pixel->kept = 1;
    keep(RECORD_PIPELINE, record, sizeof *record);
}

/* One of the game is in `games` under its state with one sample. Called with the lock held. */
static Pipeline *pipeline_of(uint64_t vertex, uint64_t pixel, const PipelineState *state, int keep_it)
{
    int is_new;
    Pipeline *known = place_of(&pipelines, name_of(vertex, pixel, state), &is_new);

    if (!is_new)
        return known;
    known->vertex = vertex;
    known->pixel = pixel;
    known->state = *state;
    if (vertex) {
        PipelineRecord record;

        memset(&record, 0, sizeof record);
        record.vertex = vertex;
        record.pixel = pixel;
        memcpy(&record.state, state, sizeof *state);
        record.state.samples = SDL_GPU_SAMPLECOUNT_1;
        if (state->samples != SDL_GPU_SAMPLECOUNT_1)
            pipeline_of(vertex, pixel, &record.state, keep_it);
        else {
            games[games_count++] = (uint32_t)(known - pipeline_places);
            if (keep_it)
                keep_pipeline(&record);
        }
    }
    return known;
}

/* Most of them are there already: only what took time counts. */
static void count(TimeOf what, uint64_t start)
{
    if (timing_start() - start > 50000)
        timing_end(what, start);
}

SDL_GPUGraphicsPipeline *known_draw(const VertexShader *vertex, uint64_t pixel, const PipelineState *state, int wait)
{
    /* Neighbours mostly have the same one. */
    static struct { uint64_t vertex, pixel; PipelineState state; Pipeline *known; } last;
    const uint64_t since = timing_start();
    Pipeline *known = last.known;
    int there;

    if (!known || last.vertex != vertex->name || last.pixel != pixel || memcmp(&last.state, state, sizeof *state)) {
        SDL_LockMutex(lock);
        known = pipeline_of(vertex->name, pixel, state, 1);
        if (known->place.stage == NOT_MADE && !wait && !known->asked) {
            if (soon_done == soon_count)
                soon_done = soon_count = 0;
            known->asked = 1;
            soon[soon_count++] = (uint32_t)(known - pipeline_places);
            SDL_BroadcastCondition(changed);
        }
        if (!known->used) {
            PipelineState single = *state;

            single.samples = SDL_GPU_SAMPLECOUNT_1;
            known->used = pipeline_of(vertex->name, pixel, &single, 1)->used = 1;
        }
        SDL_UnlockMutex(lock);
        last.vertex = vertex->name;
        last.pixel = pixel;
        last.state = *state;
        last.known = known;
    }
    if (wait) {
        make(known);
        count(TIME_PIPELINES, since);
        return known->pipeline;
    }
    SDL_LockMutex(lock);
    there = known->place.stage == MADE;
    SDL_UnlockMutex(lock);
    return there ? known->pipeline : NULL;
}

SDL_GPUGraphicsPipeline *known_pipeline(const PipelineState *state)
{
    Pipeline *known;

    SDL_LockMutex(lock);
    known = pipeline_of(0, 0, state, 0);
    SDL_UnlockMutex(lock);
    make(known);
    return known->pipeline;
}

/* Called with the lock held. */
static void queue(uint32_t place)
{
    const Pipeline *game = &pipeline_places[place];
    PipelineState state = game->state;
    const Pipeline *known;

    state.samples = ahead_samples;
    known = pipeline_of(game->vertex, game->pixel, &state, 0);
    if (known->place.stage == NOT_MADE)
        later[later_count++] = (uint32_t)(known - pipeline_places);
}

int known_ready(SDL_GPUSampleCount samples)
{
    int ready = 1;

    SDL_LockMutex(lock);
    if (ahead_samples != samples) {
        ahead_samples = samples;
        ahead_since = SDL_GetTicksNS();
        ahead_told = 0;
        later_count = later_done = 0;
        games_queued = games_count;
        for (uint32_t i = 0; i < games_queued; i++)
            if (pipeline_places[games[i]].used)
                queue(games[i]);
        later_needed = later_count;
        for (uint32_t i = 0; i < games_queued; i++) {
            if (i == games_awaited)
                later_awaited = later_count;
            if (!pipeline_places[games[i]].used)
                queue(games[i]);
        }
        if (games_awaited >= games_queued)
            later_awaited = later_count;
        SDL_BroadcastCondition(changed);
    }
    for (uint32_t i = 0; i < later_needed; i++)
        ready &= pipeline_places[later[i]].place.stage == MADE;
    SDL_UnlockMutex(lock);
    return ready;
}

void known_learn(const uint32_t (*program)[4], uint32_t length, int kind, const PixelState *pixel, const PipelineState *state)
{
    const uint64_t vertex = vertex_of(program, 0, length, kind)->place.hash, name = pixel_of(pixel)->place.hash;

    SDL_LockMutex(lock);
    pipeline_of(vertex, name, state, 0);
    SDL_UnlockMutex(lock);
}

void known_more(bool awaited)
{
    SDL_LockMutex(lock);
    if (games_queued < games_count) {
        if (later_done == later_count) {
            ahead_since = SDL_GetTicksNS();
            ahead_told = 0;
        }
        while (games_queued < games_count)
            queue(games[games_queued++]);
        SDL_BroadcastCondition(changed);
    }
    if (awaited) {
        games_awaited = games_count;
        later_awaited = later_count;
    }
    SDL_UnlockMutex(lock);
}

uint32_t known_left(uint32_t *all)
{
    uint32_t left;

    SDL_LockMutex(lock);
    *all = later_awaited;
    left = soon_count - soon_done;
    if (later_done < later_awaited || later_awaited == later_count)
        left += later_awaited - later_done + working;
    SDL_UnlockMutex(lock);
    return left;
}

/* The file */

/* Another version may have joined two shaders that no longer hand over the same, or had one for a level without fog. Called with the lock held. */
static bool still_fit(uint64_t vertex, uint64_t pixel, const PipelineState *state)
{
    const Vertex *first = (const Vertex *)find(&vertices, vertex);
    const Pixel *second = (const Pixel *)find(&pixels, pixel);
    PixelState look = second->state;
    const uint32_t sun = look.sun, needs = (sun & (SUN_SHINES | LAMPS_SHINE | IS_WATER | MIRRORS) ? VERTEX_SUNLIT : 0) | (sun & LAMPS_SHINE ? VERTEX_PAINTED : 0);

    return first->place.hash == vertex && second->place.hash == pixel && (first->kind & needs) == needs
           && !(state->has_depth && !first->about.on_screen && pixel_state_with_fog(&look));
}

/* What an earlier start wrote, as far as it is whole. Returns how many bytes of it are. */
static size_t read_records(const uint8_t *data, size_t size)
{
    size_t at = sizeof header;

    while (at + sizeof(Record) <= size) {
        const uint8_t *body = data + at + sizeof(Record);
        Record record;

        memcpy(&record, data + at, sizeof record);
        if (record.kind >= RECORDS || record.bytes > size - at - sizeof record
            || (record.kind == RECORD_PIXEL && record.bytes != sizeof(PixelState))
            || (record.kind == RECORD_PIPELINE && record.bytes != sizeof(PipelineRecord))
            || (record.kind == RECORD_VERTEX && (record.bytes < 20 || record.bytes > sizeof(VertexRecord)
                                                 || record.bytes % 16 != 4)))
            break;
        if (record.kind == RECORD_VERTEX) {
            uint32_t program[VERTEX_PROGRAM_SLOTS][4] = { 0 };

            memcpy(program, body + 4, record.bytes - 4);
            if (vertex_program_length((const uint32_t (*)[4])program, 0) == record.bytes / 16)
                vertex_of((const uint32_t (*)[4])program, 0, record.bytes / 16, body[0])->kept = 1;
        } else if (record.kind == RECORD_PIXEL) {
            PixelState state;

            memcpy(&state, body, sizeof state);
            pixel_of(&state)->kept = 1;
        } else {
            PipelineRecord pipeline;

            memcpy(&pipeline, body, sizeof pipeline);
            pipeline.state.samples = SDL_GPU_SAMPLECOUNT_1;
            SDL_LockMutex(lock);
            if (still_fit(pipeline.vertex, pipeline.pixel, &pipeline.state))
                pipeline_of(pipeline.vertex, pipeline.pixel, &pipeline.state, 0);
            SDL_UnlockMutex(lock);
        }
        at += sizeof record + record.bytes;
    }
    return at;
}

static void open_file(const char *folder)
{
    char path[1100];
    size_t size = 0, whole = 0;
    uint8_t *data;

    SDL_snprintf(path, sizeof path, "%s/shaders.bin", folder);
    data = SDL_LoadFile(path, &size);
    if (data && size >= sizeof header && size <= MOST_BYTES && !memcmp(data, &header, sizeof header))
        whole = read_records(data, size);
    /* One that was cut off, or is from another version, starts again with what is good. */
    file = fopen(path, whole && whole == size ? "ab" : "wb");
    if (!file)
        fprintf(stderr, "[GPU] cannot write %s\n", path);
    else if (!whole)
        fwrite(&header, sizeof header, 1, file);
    else if (whole != size)
        fwrite(data, whole, 1, file);
    if (file)
        fflush(file);
    SDL_free(data);
}

void known_start(SDL_GPUDevice *gpu)
{
    device = gpu;
    lock = SDL_CreateMutex();
    changed = SDL_CreateCondition();
    shader_compiler_start();
    start_threads(SDL_clamp(SDL_GetNumLogicalCPUCores() / 3, 1, MOST_THREADS), false);
}

uint32_t known_prepare(const char *folder, SDL_GPUSampleCount samples)
{
    const uint32_t before = games_count;

    open_file(folder);
    known_ready(samples);
    return games_count - before;
}
