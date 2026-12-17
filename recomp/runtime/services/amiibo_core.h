/* Virtual amiibo: the game-free core of nn::nfp (PS5_Longshot_Plus amiibo_core.h).
 *
 * One virtual NFC device. State machine, info structs and application areas follow Fritchii's rules and layouts
 * (Adapted from Fritchii, GPLv3). runtime/services/nfp.c binds the Horizon nfp:user IPC service to the functions
 * here, and runtime/ui/ps5_menu.mm picks, touches and removes a figure.
 *
 * Threads: any. One mutex guards everything; event hooks are called after it is let go. */
#ifndef RECOMP_AMIIBO_CORE_H
#define RECOMP_AMIIBO_CORE_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t id[8];
    char name[41];
} AmiiboFigure;

/* nfp result codes: module 115 | description << 9 (Horizon's encoding). 0 is success. */
#define AMIIBO_RC_DEVICE_NOT_FOUND                   0x8073u  /* 64 */
#define AMIIBO_RC_INVALID_ARGUMENT                   0x8273u  /* 65 */
#define AMIIBO_RC_WRONG_APPLICATION_AREA_SIZE        0x8873u  /* 68 */
#define AMIIBO_RC_WRONG_DEVICE_STATE                 0x9273u  /* 73 */
#define AMIIBO_RC_NFC_DISABLED                       0xA073u  /* 80 */
#define AMIIBO_RC_TAG_REMOVED                        0xC273u  /* 97 */
#define AMIIBO_RC_APPLICATION_AREA_IS_NOT_INITIALIZED 0x10073u /* 128 */
#define AMIIBO_RC_WRONG_APPLICATION_AREA_ID          0x13073u /* 152 */
#define AMIIBO_RC_APPLICATION_AREA_EXIST             0x15073u /* 168 */

/* Device states (u32, as GetDeviceState gives them). */
#define AMIIBO_STATE_INITIALIZED       0
#define AMIIBO_STATE_SEARCHING_FOR_TAG 1
#define AMIIBO_STATE_TAG_FOUND         2
#define AMIIBO_STATE_TAG_REMOVED       3
#define AMIIBO_STATE_TAG_MOUNTED       4
#define AMIIBO_STATE_UNAVAILABLE       5
#define AMIIBO_STATE_FINALIZED         6

/* Events, for hooks. */
#define AMIIBO_EV_ACTIVATE     0
#define AMIIBO_EV_DEACTIVATE   1
#define AMIIBO_EV_AVAILABILITY 2

#define AMIIBO_DEVICE_HANDLE 1u

#define AMIIBO_TAG_INFO_SIZE      0x58
#define AMIIBO_MODEL_INFO_SIZE    0x40
#define AMIIBO_COMMON_INFO_SIZE   0x40
#define AMIIBO_REGISTER_INFO_SIZE 0x100
#define AMIIBO_AREA_SIZE          0xD8

void amiibo_config(int emulation, int random_uid, int auto_touch);
void amiibo_load_options(const char *ini_path);
void amiibo_set_dir(const char *dir);
void amiibo_set_hooks(void (*signal)(int ev), void (*clear)(int ev), void (*random)(uint8_t *out, size_t n));

void amiibo_select(const AmiiboFigure *f);
void amiibo_touch(void);
void amiibo_remove(void);
int amiibo_emulation_on(void);
int amiibo_device_state(void);

uint32_t amiibo_initialize(void);
uint32_t amiibo_finalize(void);
uint32_t amiibo_list_devices(uint64_t *out, int max, int *count);
uint32_t amiibo_start_detection(void);
uint32_t amiibo_stop_detection(void);
uint32_t amiibo_mount(void);
uint32_t amiibo_unmount(void);
uint32_t amiibo_tag_info(uint8_t out[0x58]);
uint32_t amiibo_model_info(uint8_t out[0x40]);
uint32_t amiibo_common_info(uint8_t out[0x40]);
uint32_t amiibo_register_info(uint8_t out[0x100]);
uint32_t amiibo_open_area(uint32_t access_id);
uint32_t amiibo_get_area(void *out, size_t cap, size_t *got);
uint32_t amiibo_set_area(const void *in, size_t n);
uint32_t amiibo_create_area(uint32_t access_id, const void *in, size_t n);
uint32_t amiibo_recreate_area(uint32_t access_id, const void *in, size_t n);
uint32_t amiibo_area_size(uint32_t *out);
uint32_t amiibo_flush(void);
uint32_t amiibo_restore(void);

#ifdef __cplusplus
}
#endif
#endif
