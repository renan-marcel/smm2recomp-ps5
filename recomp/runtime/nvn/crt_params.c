#include "crt_params.h"

#include <math.h>
#include <string.h>

const CrtParam crt_params[CRT_PARAM_COUNT] = {
    {"crt_lottes_hardScan",    CRT_LOTTES, -8,     -20,    0,  1, 0},
    {"crt_lottes_hardPix",     CRT_LOTTES, -3,     -20,    0,  1, 0},
    {"crt_lottes_warpX",       CRT_LOTTES,  0.031f,  0,  125, 10, 3},
    {"crt_lottes_warpY",       CRT_LOTTES,  0.041f,  0,  125, 10, 3},
    {"crt_lottes_maskDark",    CRT_LOTTES,  0.5f,    0,   20,  1, 1},
    {"crt_lottes_maskLight",   CRT_LOTTES,  1.5f,    0,   20,  1, 1},
    {"crt_lottes_brightBoost", CRT_LOTTES,  1,       0,  200,  5, 2},
    {"crt_lottes_bloomAmount", CRT_LOTTES,  0.15f,   0,  100,  5, 2},
    {"crt_hyllian_SCANLINES",       CRT_HYLLIAN, 0.72f, 0, 100, 2, 2},
    {"crt_hyllian_MASK_INTENSITY",  CRT_HYLLIAN, 0.5f,  0,  10, 1, 1},
    {"crt_hyllian_BRIGHTBOOST",     CRT_HYLLIAN, 1.5f,  0,  20, 1, 1},
    {"crt_hyllian_SHARPER",        CRT_HYLLIAN, 0,     0,   1, 1, 0},
    {"crt_zfast_BLURSCALEX",  CRT_ZFAST, 0.30f,  0, 100, 5, 2},
    {"crt_zfast_LOWLUMSCAN",  CRT_ZFAST, 6,      0, 100, 5, 1},
    {"crt_zfast_HILUMSCAN",   CRT_ZFAST, 8,      0,  50, 1, 0},
    {"crt_zfast_BRIGHTBOOST", CRT_ZFAST, 1.25f, 50, 150, 5, 2},
    {"crt_zfast_MASK_DARK",   CRT_ZFAST, 0.25f,  0, 100, 5, 2},
    {"crt_zfast_MASK_FADE",   CRT_ZFAST, 0.80f,  0, 100, 5, 2},
    [CRT_PARAM_SCANLINES_INTENSITY] = {"crt_scanlines_intensity", CRT_SCANLINES, 0.35f, 0, 100, 5, 2},
};
static const char *const keys[] = {"lottes_consumer_tv", "hyllian_fast", "zfast_crt", "scanlines", "off"};
static const float factors[] = {1, 10, 100, 1000};

int crt_param_index(int bind) {
    if (bind >= CRT_BIND_FIRST && bind < CRT_BIND_RESTORE) return bind - CRT_BIND_FIRST;
    return bind == CRT_BIND_SCANLINES_INTENSITY ? CRT_PARAM_SCANLINES_INTENSITY : -1;
}

const char *crt_profile_key(CrtProfile profile) {
    return keys[(unsigned)profile <= CRT_OFF ? profile : CRT_OFF];
}

CrtProfile crt_profile_parse(const char *key) {
    for (int i = 0; i < CRT_OFF; ++i)
        if (!strcmp(key, keys[i])) return (CrtProfile)i;
    return CRT_OFF;
}

float crt_param_clamp(const CrtParam *param, float value) {
    if (!isfinite(value)) return param->initial;
    if (param->profile == CRT_HYLLIAN && param->max == 1) return value >= 0.5f;
    const float factor = factors[param->decimals];
    return fminf(fmaxf(value, param->min / factor), param->max / factor);
}

int crt_param_to_menu(const CrtParam *param, float value) {
    return (int)lroundf(crt_param_clamp(param, value) * factors[param->decimals]);
}

float crt_param_from_menu(const CrtParam *param, int value) {
    return crt_param_clamp(param, value / factors[param->decimals]);
}

void crt_reset(float values[CRT_PARAM_COUNT], CrtProfile profile) {
    for (int i = 0; i < CRT_PARAM_COUNT; ++i)
        if (crt_params[i].profile == profile) values[i] = crt_params[i].initial;
}

void crt_pack(float pc[CRT_PC_FLOATS], CrtProfile profile, const float values[CRT_PARAM_COUNT],
              const float rect[4], int sw, int sh, int mode) {
    memset(pc, 0, CRT_PC_FLOATS * sizeof *pc);
    memcpy(pc, rect, 4 * sizeof *pc);
    pc[4] = (float)sw;
    pc[5] = (float)sh;
    pc[6] = (float)mode;
    pc[18] = pc[19] = 1;
    int slot = 8;
    for (int i = 0; i < CRT_PARAM_COUNT; ++i)
        if (crt_params[i].profile == profile)
            pc[slot++] = crt_param_clamp(&crt_params[i], values[i]);
}
