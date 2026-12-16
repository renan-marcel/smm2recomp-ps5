#include "nvn/crt_params.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main(void) {
    float values[CRT_PARAM_COUNT];
    for (int i = 0; i < CRT_PARAM_COUNT; ++i) values[i] = NAN;
    CHECK(crt_profile_parse("not_a_profile") == CRT_OFF);
    for (int profile = CRT_LOTTES; profile <= CRT_OFF; ++profile)
        CHECK(crt_profile_parse(crt_profile_key((CrtProfile)profile)) == (CrtProfile)profile);

    const float rect[] = {17.5f, 32, 320, 240};
    for (int profile = CRT_LOTTES; profile < CRT_OFF; ++profile) {
        crt_reset(values, (CrtProfile)profile);
        float pc[CRT_PC_FLOATS];
        crt_pack(pc, (CrtProfile)profile, values, rect, 160, 120, CRT_PLACED);
        CHECK(!memcmp(pc, rect, sizeof rect));
        CHECK(pc[4] == 160 && pc[5] == 120 && pc[6] == CRT_PLACED && pc[7] == 0);
        CHECK(pc[16] == 0 && pc[17] == 0 && pc[18] == 1 && pc[19] == 1);
        int slot = 8;
        for (int i = 0; i < CRT_PARAM_COUNT; ++i) {
            const CrtParam *p = &crt_params[i];
            CHECK(crt_param_to_menu(p, crt_param_from_menu(p, p->min - 1)) == p->min);
            CHECK(crt_param_to_menu(p, crt_param_from_menu(p, p->max + 1)) == p->max);
            CHECK(crt_param_clamp(p, INFINITY) == p->initial);
            if (p->profile == (CrtProfile)profile) {
                CHECK(values[i] == p->initial && pc[slot++] == p->initial);
            } else if ((int)p->profile > profile) {
                CHECK(isnan(values[i]));
            }
        }
        while (slot < 16) CHECK(pc[slot++] == 0);
    }
    CHECK(values[2] == 0.031f && values[3] == 0.041f);
    puts("all passed");
}
