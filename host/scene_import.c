/* SEND SCENE -> preset source. Reads lines "NAME|JHSCENE1 <518 hex digits>"
 * or, from SEND ALL, "NAME|JHUSER1 <256 hex digits>" (a saved user sound)
 * (as the receiver page shows them) and prints the jh_preset_pool and
 * jh_presets tables for jh_presets.c, one scene per line, in order: the
 * mode/split/morph and, per engine, every mapped CC that differs from the
 * defaults (shared effect CCs go in Jekyll's list). Checks that applying the
 * entry to the defaults gives back exactly the captured sound. JHUSER1
 * lines also bring their arpeggiators. */
#include "jh_presets.h"
#include "jh_fx.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

static int hexval(int c) { return isdigit(c) ? c - '0' : (tolower(c) - 'a' + 10); }
static uint8_t pool[8192];
static unsigned used = 1;               /* offset 0: the empty list */
static char table[64][200];
static unsigned scenes;
static unsigned put(const uint8_t *list, unsigned n)
{
    unsigned at = used;
    if (used + n + 1 > sizeof pool) { fprintf(stderr, "pool full\n"); return 0; }
    for (unsigned i = 0; i < n; ++i) pool[used++] = list[i];
    pool[used++] = 0;
    return at;
}
int main(void)
{
    char line[2048];
    int bad = 0;
    while (fgets(line, sizeof line, stdin)) {
        char *bar = strchr(line, '|'), *hex = strstr(line, "JHSCENE1 "), *user = strstr(line, "JHUSER1 ");
        if (!bar || (!hex && !user)) continue;
        *bar = 0;
        char name[32]; snprintf(name, sizeof name, "%s", line);
        for (char *p = name; *p; ++p) *p = (char)toupper((unsigned char)*p);
        uint8_t b[259] = {0}, arp[15] = {0};
        if (user) {                    /* user record -> the SEND SCENE layout */
            uint8_t r[128]; unsigned sum = 0;
            user += 8;
            for (int i = 0; i < 128; ++i) {
                if (!isxdigit((unsigned char)user[2 * i]) || !isxdigit((unsigned char)user[2 * i + 1])) { fprintf(stderr, "%s: short or bad hex\n", name); bad = 1; goto next; }
                r[i] = (uint8_t)(hexval(user[2 * i]) * 16 + hexval(user[2 * i + 1]));
                if (i < 127) sum += r[i];
            }
            if (r[0] != 0x4a || r[126] != 0x48 || (sum & 127U) != r[127]) { fprintf(stderr, "%s: not a user sound\n", name); bad = 1; goto next; }
            b[0] = r[2]; b[1] = r[3]; b[2] = r[4];
            if (r[124] == 1) memcpy(arp, r + 110, 15);       /* its arpeggiators */
            for (unsigned i = 0; i < 12U; ++i) b[3 + JH_FX_ECHO_MODE + i] = r[5 + i];
            unsigned at = 17;
            for (unsigned e = 0; e < 2; ++e)
                for (unsigned i = 0; i < JH_DEFAULT_PAIRS && jh_defaults[e][2 * i] && at < 126U; ++i)
                    b[3 + 128 * e + jh_defaults[e][2 * i]] = r[at++];
        } else {
            hex += 9;
            for (int i = 0; i < 259; ++i) {
                if (!isxdigit((unsigned char)hex[2 * i]) || !isxdigit((unsigned char)hex[2 * i + 1])) { fprintf(stderr, "%s: short or bad hex\n", name); bad = 1; goto next; }
                b[i] = (uint8_t)(hexval(hex[2 * i]) * 16 + hexval(hex[2 * i + 1]));
            }
        }
        {
            const uint8_t *cc[2] = {b + 3, b + 3 + 128};
            uint8_t list[2][128]; unsigned n[2] = {0, 0};
            uint8_t mapped[2][128] = {{0}}, want[2][128] = {{0}}, got[2][128] = {{0}};
            for (unsigned e = 0; e < 2; ++e)
                for (unsigned i = 0; i < JH_DEFAULT_PAIRS && jh_defaults[e][2 * i]; ++i) {
                    unsigned c = jh_defaults[e][2 * i];
                    mapped[e][c] = 1; got[e][c] = jh_defaults[e][2 * i + 1]; want[e][c] = cc[e][c];
                    if (cc[e][c] != jh_defaults[e][2 * i + 1]) { list[e][n[e]++] = (uint8_t)c; list[e][n[e]++] = cc[e][c]; }
                }
            for (unsigned c = JH_FX_ECHO_MODE; c <= JH_FX_ECHO_PINGPONG; ++c) {
                mapped[0][c] = 1; got[0][c] = (uint8_t)jh_fx_default(c); want[0][c] = cc[0][c];
                if (cc[0][c] != jh_fx_default(c)) { list[0][n[0]++] = (uint8_t)c; list[0][n[0]++] = cc[0][c]; }
            }
            for (unsigned e = 0; e < 2; ++e) {
                if (n[e] / 2 >= JH_PRESET_PAIRS) { fprintf(stderr, "%s: %u changes, room for %d\n", name, n[e] / 2, JH_PRESET_PAIRS - 1); bad = 1; }
                for (unsigned i = 0; i < n[e]; i += 2) got[e][list[e][i]] = list[e][i + 1];
                for (unsigned c = 0; c < 128; ++c) if (mapped[e][c] && got[e][c] != want[e][c]) { fprintf(stderr, "%s: CC %u mismatch\n", name, c); bad = 1; }
            }
            static const char *const modes[4] = {"JH_MODE_JEKYLL", "JH_MODE_HYDE", "JH_MODE_SPLIT", "JH_MODE_LAYER"};
            unsigned oj = put(list[0], n[0]), oh = put(list[1], n[1]);
            char a[80] = "{ 0 }";
            if (arp[14]) { int at = snprintf(a, sizeof a, "{"); for (unsigned i = 0; i < 15; ++i) at += snprintf(a + at, sizeof a - (size_t)at, " %u%s", arp[i], i < 14 ? "," : " }"); }
            if (scenes < 64) snprintf(table[scenes++], sizeof table[0], "    { \"%s\", %s, %u, %u, %u, %u, %s },", name, modes[b[0] & 3], b[1], b[2], oj, oh, a);
        }
    next:;
    }
    if (scenes != JH_SCENES) fprintf(stderr, "%u scenes, JH_SCENES is %d\n", scenes, JH_SCENES);
    printf("/* Made by host/scene_import from the scene lines, %u bytes. */\n", used);
    printf("TM_DATA const uint8_t jh_preset_pool[%u] = {\n    0,", used);
    for (unsigned i = 1, k = 0; i < used; ++i) {
        if (k % 16 == 0) printf("\n   ");
        printf(" %u,", pool[i]); ++k;
        if (!pool[i] && (k & 1)) { printf("\n"); k = 0; continue; }       /* a list ends */
    }
    printf("};\n\nTM_DATA const jh_preset_t jh_presets[JH_SCENES] = {\n");
    for (unsigned i = 0; i < scenes; ++i) printf("%s\n", table[i]);
    printf("};\n");
    return bad;
}
