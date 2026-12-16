#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { CRT_LOTTES, CRT_HYLLIAN, CRT_ZFAST, CRT_SCANLINES, CRT_OFF } CrtProfile;
enum { CRT_BIND_PROFILE = 32, CRT_BIND_FIRST = 33, CRT_BIND_RESTORE = 51,
       CRT_BIND_SCANLINES_INTENSITY = 52 };
enum { CRT_PARAM_SCANLINES_INTENSITY = CRT_BIND_RESTORE - CRT_BIND_FIRST, CRT_PARAM_COUNT };

typedef struct {
    const char *key;
    CrtProfile profile;
    float initial;
    int min, max, step, decimals;
} CrtParam;

extern const CrtParam crt_params[CRT_PARAM_COUNT];
int crt_param_index(int bind);  // -1 for the profile selector, restore action and unrelated binds
const char *crt_profile_key(CrtProfile profile);
CrtProfile crt_profile_parse(const char *key);
float crt_param_clamp(const CrtParam *param, float value);
int crt_param_to_menu(const CrtParam *param, float value);
float crt_param_from_menu(const CrtParam *param, int value);
void crt_reset(float values[CRT_PARAM_COUNT], CrtProfile profile);

enum { CRT_SRC, CRT_PRE, CRT_PLACED };
enum { CRT_PC_FLOATS = 20 };
// xywh in destination pixels, source grid, mode, then the active profile's parameters.
void crt_pack(float pc[CRT_PC_FLOATS], CrtProfile profile, const float values[CRT_PARAM_COUNT],
              const float rect[4], int sw, int sh, int mode);

#ifdef __cplusplus
}
#endif
