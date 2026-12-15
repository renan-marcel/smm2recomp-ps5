// Pipeline preparation's files (docs/ps5-shader-pipeline-preparation.md): the catalog of pipeline recipes observed
// where the renderer really creates them (exec.c build_pipeline / build_compute), the programs those recipes name
// (the game's shader code, by the hash of its bytes), and the VkPipelineCache blob with the device it belongs to.
//
// No Vulkan here: the renderer serialises its own state (exec.c) and the catalog keeps it as bytes, so the formats
// are tested on the host with synthetic data (tools/test_pipeline_catalog.c, make test-pipeline-catalog).
//
// Layout of a cache directory (in the data root: rt.h rt_data_file):
//   cache/pipelines/observed.bin            recipes, appended as they are seen (one file per installation)
//   cache/pipelines/programs/<hash>.bin     a stage's code, named by its content hash (verified on read)
//   cache/vk/<vendor>-<device>-<driver>-<uuid>/pipelines.vkcache   the driver's VkPipelineCache data
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PCAT_VERSION 1u           // observed.bin's format; a file of another version is set aside, not read
#define PCAT_MAX_STATE 4096u      // bytes of a recipe's state (a record that claims more is invalid)
#define PCAT_MAX_PROGRAM (1u << 20)  // bytes of one stage's code
#define PCAT_STAGES 3             // vertex, fragment, geometry (compute recipes use stage 0)
#define PCAT_VK_MAX_BLOB (512u << 20)

enum { PCAT_GRAPHICS = 1, PCAT_COMPUTE = 2 };

uint64_t pcat_hash(const void *p, size_t n);  // FNV-1a 64 (stable: names files)

// A recipe as read back: the stage code it names, the renderer's state bytes, and when it was first needed.
typedef struct {
    uint32_t kind;                       // PCAT_GRAPHICS / PCAT_COMPUTE
    uint32_t first_frame;                // presented frames when first created (warm-up order: first frame first)
    uint64_t code_hash[PCAT_STAGES];     // 0: no such stage
    uint32_t code_len[PCAT_STAGES];
    uint32_t state_len;
    const uint8_t *state;                // the renderer's canonical state (exec.c), state_len bytes
    uint64_t id;                         // the recipe's identity: hash of everything above but first_frame
} PcatRecipe;

// ---- the catalog file (observed.bin)
typedef struct PcatWriter PcatWriter;
// Opens (creating) the catalog at path for appending; the recipes already there are known (no duplicates).
// NULL when it can't be written (the renderer then just doesn't record).
PcatWriter *pcat_writer_open(const char *path);
// Appends a recipe unless one with the same identity is there. true: written now.
bool pcat_writer_add(PcatWriter *w, const PcatRecipe *r);
size_t pcat_writer_count(const PcatWriter *w);
void pcat_writer_close(PcatWriter *w);

// Reads every valid recipe of the catalog at path, in file order (invalid records are skipped one by one, a cut tail
// is ignored). fn's recipe is valid only during the call. Returns the recipes read, -1 when the file is missing or of
// another format version; *skipped (optional) counts records thrown away.
typedef void (*PcatRecipeFn)(const PcatRecipe *r, void *ud);
long pcat_read(const char *path, PcatRecipeFn fn, void *ud, long *skipped);

// ---- programs (programs/<hash>.bin): write-once, atomic; read back only when the bytes still hash to the name
bool pcat_program_put(const char *dir, uint64_t hash, const void *code, size_t len);
bool pcat_program_has(const char *dir, uint64_t hash);
uint8_t *pcat_program_get(const char *dir, uint64_t hash, size_t *len);  // malloc'd; NULL: missing or damaged

// ---- the VkPipelineCache blob and its device
typedef struct {
    uint32_t vendor_id, device_id, driver_version;
    uint8_t uuid[16];  // VkPhysicalDeviceProperties::pipelineCacheUUID
} PcatDevice;
// The device's directory name: <vendor>-<device>-<driver>-<uuid hex>
void pcat_device_dir(const PcatDevice *d, char *out, size_t n);
// Reads the blob saved for this device: NULL (start empty) when missing, cut, damaged, or written for another device
// or driver - checked against our header and against Vulkan's own header (VkPipelineCacheHeaderVersionOne).
uint8_t *pcat_vkcache_read(const char *path, const PcatDevice *d, size_t *size);
// Writes the blob to a temporary file in the same directory and renames it over the old one once it is all written;
// the old file stays when anything fails.
bool pcat_vkcache_write(const char *path, const PcatDevice *d, const void *data, size_t size);
uint8_t *pcat_vkcache_read_generation(const char *path, const PcatDevice *d, size_t *size, uint64_t *generation);
bool pcat_vkcache_write_generation(const char *path, const PcatDevice *d, const void *data, size_t size,
                                   uint64_t generation);

// mkdir -p (0755)
void pcat_mkdirs(const char *dir);

#ifndef _WIN32
// Append-only shader archive. The in-memory index contains offsets; shader payloads stay on disk.
typedef struct PcatSpv PcatSpv;
PcatSpv *pcat_spv_open(const char *path);
void pcat_spv_close(PcatSpv *cache);
bool pcat_spv_has(PcatSpv *cache, uint64_t key);
uint32_t *pcat_spv_load(PcatSpv *cache, uint64_t key, size_t *words);
bool pcat_spv_store(PcatSpv *cache, uint64_t key, const uint32_t *code, size_t words);
bool pcat_spv_sync(PcatSpv *cache);
#endif
