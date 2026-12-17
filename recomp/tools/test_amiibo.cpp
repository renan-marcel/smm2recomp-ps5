// Host unit tests for virtual Amiibo: amiibo_core state machine + application areas + AmiiboCatalogue reader +
// MenuModel AmiiboHost bridge.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../runtime/services/amiibo_core.h"
#include "../runtime/ui/ps5menu/AmiiboCatalogue.hpp"
#include "../runtime/ui/ps5menu/MenuModel.hpp"

static int g_fail;
#define CHECK(cond, ...) do { \
    if (!(cond)) { fprintf(stderr, "FAIL line %d: ", __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); g_fail++; } \
} while (0)

static int g_ev_sig[3], g_ev_clr[3];
static void on_sig(int ev) { if (ev >= 0 && ev < 3) g_ev_sig[ev]++; }
static void on_clr(int ev) { if (ev >= 0 && ev < 3) g_ev_clr[ev]++; }
static uint8_t g_rand_seq = 1;
static void on_rand(uint8_t *out, size_t n) { for (size_t i = 0; i < n; i++) out[i] = g_rand_seq++; }

static void test_core() {
    amiibo_set_dir("/tmp/smm2_amiibo_test_user");
    amiibo_set_hooks(on_sig, on_clr, on_rand);
    amiibo_config(1, 0, 0);

    CHECK(amiibo_initialize() == 0, "initialize");
    CHECK(amiibo_device_state() == AMIIBO_STATE_INITIALIZED, "state initialized");

    uint64_t devs[4] = {};
    int cnt = 0;
    CHECK(amiibo_list_devices(devs, 4, &cnt) == 0 && cnt == 1 && devs[0] == AMIIBO_DEVICE_HANDLE, "list devices");

    AmiiboFigure fig{};
    uint8_t id[8] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02};
    memcpy(fig.id, id, 8);
    snprintf(fig.name, sizeof fig.name, "Mario");
    amiibo_select(&fig);

    CHECK(amiibo_start_detection() == 0, "start detection");
    CHECK(amiibo_device_state() == AMIIBO_STATE_SEARCHING_FOR_TAG, "searching");

    amiibo_touch();
    CHECK(amiibo_device_state() == AMIIBO_STATE_TAG_FOUND, "tag found");
    CHECK(g_ev_sig[AMIIBO_EV_ACTIVATE] == 1, "activate event signaled");

    uint8_t tag1[AMIIBO_TAG_INFO_SIZE], tag2[AMIIBO_TAG_INFO_SIZE];
    CHECK(amiibo_tag_info(tag1) == 0 && amiibo_tag_info(tag2) == 0, "tag_info stable");
    CHECK(tag1[0x0A] == 7 && memcmp(tag1, tag2, 7) == 0, "stable UID matches");

    amiibo_config(1, 1, 0);
    CHECK(amiibo_tag_info(tag1) == 0 && amiibo_tag_info(tag2) == 0, "tag_info random");
    CHECK(memcmp(tag1, tag2, 7) != 0, "random UID differs");

    CHECK(amiibo_mount() == 0 && amiibo_device_state() == AMIIBO_STATE_TAG_MOUNTED, "mounted");
    uint8_t model[AMIIBO_MODEL_INFO_SIZE], common[AMIIBO_COMMON_INFO_SIZE], reg[AMIIBO_REGISTER_INFO_SIZE];
    CHECK(amiibo_model_info(model) == 0 && model[6] == 0x00, "model_info");
    CHECK(amiibo_common_info(common) == 0, "common_info");
    CHECK(amiibo_register_info(reg) == 0 && memcmp(reg + 0x5C, "Mario", 5) == 0, "register_info");

    uint8_t area_in[AMIIBO_AREA_SIZE], area_out[AMIIBO_AREA_SIZE];
    memset(area_in, 0x5A, sizeof area_in);
    CHECK(amiibo_recreate_area(0x12345678u, area_in, sizeof area_in) == 0, "recreate_area");
    CHECK(amiibo_open_area(0x12345678u) == 0, "open_area");
    size_t got = 0;
    CHECK(amiibo_get_area(area_out, sizeof area_out, &got) == 0 && got == AMIIBO_AREA_SIZE &&
          memcmp(area_in, area_out, AMIIBO_AREA_SIZE) == 0, "get_area roundtrip");

    amiibo_remove();
    CHECK(amiibo_device_state() == AMIIBO_STATE_TAG_REMOVED, "removed");
    CHECK(amiibo_stop_detection() == 0 && amiibo_device_state() == AMIIBO_STATE_INITIALIZED, "stop detection");
    CHECK(amiibo_finalize() == 0, "finalize");
}

static void test_catalogue() {
    const std::string dir = "/tmp/smm2_amiibo_cat_test";
    system(("rm -rf " + dir + " && mkdir -p " + dir).c_str());

    // Write a 1-entry valid LSAMIIBO v1 catalogue with a 2x2 RGBA8 zstd frame
    const uint8_t pixels[16] = {
        255, 0, 0, 255,  0, 255, 0, 255,
        0, 0, 255, 255,  255, 255, 255, 255,
    };
    uint8_t comp[128];
    size_t csz = ZSTD_compress(comp, sizeof comp, pixels, sizeof pixels, 1);
    CHECK(!ZSTD_isError(csz), "zstd compress");

    FILE *pak = fopen((dir + "/figures.pak").c_str(), "wb");
    fwrite(comp, 1, csz, pak);
    fclose(pak);

    uint8_t head[16] = {'L','S','A','M','I','I','B','O', 1,0,0,0, 1,0,0,0};
    uint8_t rec[136] = {};
    rec[7] = 0x02;
    rec[16] = (uint8_t)(csz & 0xFF);
    rec[17] = (uint8_t)((csz >> 8) & 0xFF);
    rec[20] = 2;  // w=2
    rec[22] = 2;  // h=2
    memcpy(rec + 24, "Mario", 5);
    memcpy(rec + 72, "Super Mario", 11);
    memcpy(rec + 104, "Mario", 5);

    FILE *idx = fopen((dir + "/amiibo.idx").c_str(), "wb");
    fwrite(head, 1, sizeof head, idx);
    fwrite(rec, 1, sizeof rec, idx);
    fclose(idx);

    std::vector<menu_ps5::amiibo::Entry> entries;
    CHECK(menu_ps5::amiibo::load(dir, entries) && entries.size() == 1, "load catalogue");
    CHECK(entries[0].name == "Mario" && entries[0].series == "Super Mario" && entries[0].id_str == "0000000000000002", "entry metadata");
    CHECK(menu_ps5::amiibo::find(entries, "0x0000000000000002") == 0, "find by hex");

    std::vector<uint8_t> rgba;
    CHECK(menu_ps5::amiibo::picture(dir, entries[0], rgba) && rgba.size() == 16 && memcmp(rgba.data(), pixels, 16) == 0, "picture decode");
}

struct FakeHost : menu_ps5::AmiiboHost {
    int touches = 0, selects = 0, saves = 0;
    menu_ps5::Reader::State st = menu_ps5::Reader::Seeking;
    void configure(bool, bool, bool) override {}
    void select(const char *, const char *) override { selects++; }
    void touch(bool on) override { if (on) touches++, st = menu_ps5::Reader::Mounted; else st = menu_ps5::Reader::Removed; }
    menu_ps5::Reader::State status() override { return st; }
    void save_prefs(bool, bool, bool, const char *, const char *) override { saves++; }
};

static void test_host_bridge() {
    menu_ps5::Model m;
    FakeHost h;
    m.amiibo_host = &h;
    m.open();
    m.set_figure(1);
    CHECK(h.touches == 0, "no auto-touch while browsing inside menu");
    CHECK(h.saves >= 1, "prefs saved on figure change");
    m.close();
    CHECK(h.touches == 1, "single auto-touch on close when selection changed during search");
}

int main() {
    test_core();
    test_catalogue();
    test_host_bridge();
    if (g_fail) { fprintf(stderr, "%d FAILED\n", g_fail); return 1; }
    printf("all amiibo tests passed\n");
    return 0;
}
