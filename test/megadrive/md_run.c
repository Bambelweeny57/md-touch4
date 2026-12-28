// Plays a game on the PC: md_run rom frames [region] [frame:buttons:length ...] [shot=frame,frame...] [state=frame]
// state: there the game is saved, spoiled and loaded again, which should not make any difference. Saves shot_<frame>.ppm, sound.raw (48 kHz stereo) and tells how quick it was
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "md.h"

static uint16_t ram[0x8000], vram[0x8000], frame[MD_W * MD_H];
static uint8_t zram[0x2000], sram[0x10000];

static void shot(int n)
{
    char name[40];
    sprintf(name, "shot_%05d.ppm", n);
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 %d %d 255\n", md.width, md.height);
    for (int y = 0; y < md.height; y++)
        for (int x = 0; x < md.width; x++) {
            const uint16_t c = frame[y * MD_W + x];
            const uint8_t rgb[3] = { (c >> 11) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31 };
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    uint8_t *rom = calloc(1, 8 << 20);
    size_t size = md_prepare_rom(rom, fread(rom, 1, 8 << 20, f));
    fclose(f);
    if (!size) { printf("not a game\n"); return 1; }
    const md_memory_t m = { ram, vram, zram, sram };
    md_init(&m);
    md_insert((uint16_t *)rom, size, argc > 3 ? atoi(argv[3]) : 0);
    md_sound_rate_set(md.pal ? 49.7015 : 59.9221, 48000);
    char name[49];
    md_game_name(name);
    printf("%s; %u KB, %s\n", name, (unsigned)size / 1024, md.pal ? "PAL" : "NTSC");
    FILE *snd = fopen("sound.raw", "wb");
    int peak = 0;
    const clock_t start = clock();
    for (int n = 1; n <= atoi(argv[2]); n++) {
        md.pad[0] = 0;
        bool take = n == atoi(argv[2]);
        for (int i = 4; i < argc; i++) {
            int at, buttons, len;
            if (!strncmp(argv[i], "shot=", 5)) {
                for (char *p = argv[i] + 5; *p; p += strcspn(p, ","), p += *p == ',') take |= atoi(p) == n;
            } else if (sscanf(argv[i], "%d:%i:%d", &at, &buttons, &len) == 3 && n >= at && n < at + len) md.pad[0] |= buttons;
        }
        for (int i = 4; i < argc; i++)
            if (!strncmp(argv[i], "state=", 6) && atoi(argv[i] + 6) == n) {
                uint8_t *a = malloc(md_state_save(NULL)), *b = malloc(md_sound_state_save(NULL)), *keep = malloc(sizeof sram);
                const uint16_t pad = md.pad[0];
                const size_t na = md_state_save(a), nb = md_sound_state_save(b);
                memcpy(keep, sram, sizeof sram);
                md_insert((uint16_t *)rom, size, argc > 3 ? atoi(argv[3]) : 0);
                for (int k = 0; k < 90; k++) { md.pad[0] = k & 8 ? 0xff : 0; md_frame(frame); }
                memcpy(sram, keep, sizeof sram);
                md_state_load(a);
                md_sound_state_load(b);
                md.pad[0] = pad;
                printf("state: %u + %u bytes\n", (unsigned)na, (unsigned)nb);
            }
        md_frame(frame);
        fwrite(md.sound, 4, md.sound_n, snd);
        for (int i = 0; i < 2 * md.sound_n; i++) if (abs(md.sound[i]) > peak) peak = abs(md.sound[i]);
        if (take) shot(n);
    }
    printf("%.3f ms a frame; loudest %d; pc %06x, sr %04x, Z80 pc %04x%s\n", (clock() - start) * 1000.0 / CLOCKS_PER_SEC / atoi(argv[2]),
           peak, md.cpu.pc, m68k_sr(&md.cpu), md.z80.pc.w,
           md.sram_dirty ? "; saved something" : "");
    fclose(snd);
    return 0;
}
