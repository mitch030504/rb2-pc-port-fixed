// C interface of RB2Effects.dll, worked out from its 14 exports.
// Offsets, counts and sizes come from the binary. Export names are real; all other
// names are mine, and anything marked "inferred" is a reading of how the value is used.
#pragma once
#include <cstddef>
#include <cstdint>

using Xv2FxPack = void*;  // from xv2fx_open
using Xv2FxRun = void*;   // from xv2fx_start

struct Xv2FxActor {        // read by xv2fx_step
    char name[0x20];       // inferred: 32-byte text field
    float transform[16];   // inferred: 4x4 matrix
};

struct Xv2FxCommand {      // cleared, then filled by xv2fx_command
    int32_t program;       // inferred: index for xv2fx_program
    float world[16];       // of a model, identity for particles and trails
    uint32_t pad44;
    const void* constantsA[9];  // vertex constants per slot, null for an unused slot
    int32_t constantsASize[9];
    uint32_t padB4;
    const void* constantsB[9];  // pixel constants
    int32_t constantsBSize[9];
    int32_t textures[16];       // index for xv2fx_texture, -1 none, -2 the scene, -3 its depth (inferred)
    int32_t samplers[16];       // bits 0-1 and 2-3 address modes, 4 and 6 filters, 0x100 for the scene
    uint32_t pad1A4;
    const float* vertices;      // 17 per vertex: position, normal, tangent, UV, colour, second UV
    int32_t vertexCount;
    uint32_t pad1B4;
    const int32_t* indices;     // null when indexCount < 1
    int32_t indexCount;
    uint8_t state[6];           // blend, cull, depth test, depth write, glare, low resolution
    uint8_t pad1CA[6];
};

static_assert(sizeof(void*) != 8 || sizeof(Xv2FxActor) == 0x60);
static_assert(offsetof(Xv2FxCommand, constantsA) == 0x48);
static_assert(offsetof(Xv2FxCommand, constantsASize) == 0x90);
static_assert(offsetof(Xv2FxCommand, constantsB) == 0xB8);
static_assert(offsetof(Xv2FxCommand, constantsBSize) == 0x100);
static_assert(offsetof(Xv2FxCommand, textures) == 0x124);
static_assert(offsetof(Xv2FxCommand, samplers) == 0x164);
static_assert(offsetof(Xv2FxCommand, vertices) == 0x1A8);
static_assert(offsetof(Xv2FxCommand, indices) == 0x1B8);
static_assert(offsetof(Xv2FxCommand, state) == 0x1C4);
static_assert(sizeof(Xv2FxCommand) == 0x1D0);

extern "C" {
Xv2FxPack xv2fx_open(const char* path);  // .xv2pack; text encoding not confirmed
Xv2FxPack xv2fx_open_data(const void* data, int32_t size);  // not in the original: for files that are protected on the disk
void xv2fx_close(Xv2FxPack);
int32_t xv2fx_program_count(Xv2FxPack);
int32_t xv2fx_program(Xv2FxPack, int32_t index, const void** codeA, int32_t* sizeA,
                      const void** codeB, int32_t* sizeB);  // each out pointer may be null
int32_t xv2fx_texture_count(Xv2FxPack);
// format is a DXGI_FORMAT. levels and levelSizes (bytes) need room for 16 entries.
int32_t xv2fx_texture(Xv2FxPack, int32_t index, int32_t* format, int32_t* width, int32_t* height,
                      int32_t* levelCount, const void** levels, int32_t* levelSizes);
Xv2FxRun xv2fx_start(Xv2FxPack, int32_t effect);
void xv2fx_stop(Xv2FxRun);
void xv2fx_event(Xv2FxRun, int32_t event);
// frames is time in 1/60 second, multiplied by timeScale from script.json. One call plays at most 10 frames.
// matrix (16 floats) and vector (3 floats) may be null.
void xv2fx_step(Xv2FxRun, float frames, const Xv2FxActor* actors, int32_t actorCount,
                const float* matrix, const float* vector);
// Returns how many commands there are, or -1. camera (3 floats) may be null.
int32_t xv2fx_draw(Xv2FxRun, const float* viewProjection, const float* view, const float* camera);
int32_t xv2fx_command(Xv2FxRun, int32_t index, Xv2FxCommand* out);  // 1 on success
int32_t xv2fx_last_error(char* buffer, int32_t capacity);
int32_t xv2fx_run_info(Xv2FxRun, char* buffer, int32_t capacity);
}
