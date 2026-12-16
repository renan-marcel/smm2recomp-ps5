// The SMM1 costumes' list (res names: "Mario_Lui" for Model/M1_Player_Chara_Mario_Lui.szs): filled from the dump by
// costume_gen.c, or - where there is no dump, the PS5 - from costumes.txt, which tools/gen_smm1_mods.c writes next to
// the generated files (one name a line).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char (*g_costumes)[48];
static int g_ncostumes, g_cap;

int costume_count(void) { return g_ncostumes; }
const char *costume_res(int i) { return i >= 0 && i < g_ncostumes ? g_costumes[i] : NULL; }

void costume_index_add(const char *res) {
    if (!res || !res[0]) return;
    if (g_ncostumes == g_cap) {
        int cap = g_cap ? g_cap * 2 : 128;
        void *p = realloc(g_costumes, (size_t)cap * sizeof *g_costumes);
        if (!p) return;
        g_costumes = p, g_cap = cap;
    }
    snprintf(g_costumes[g_ncostumes++], 48, "%s", res);
}

// the names in path, added in order (blank lines and line ends skipped); how many, 0 if there is no such file
int costume_list_from_index(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[128];
    int n = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0]) costume_index_add(line), n++;
    }
    fclose(f);
    return n;
}
