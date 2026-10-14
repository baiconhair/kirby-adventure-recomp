#include <stdio.h>
#include <stdint.h>
#include "nes_runtime.h"
#include "mapper.h"

void inspect_water_frame(uint64_t frame) {
    if (g_ram[0x055E] == 0) return;
    int mirroring = mapper_get_mirroring();
    uint8_t room = g_ram[0x055E];
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    
    // Print every 120 frames
    if (frame % 120 == 0) {
        printf("Frame %llu: Room=%d Screens=%d Mirroring=%d Mask=%02X\n",
               (unsigned long long)frame, room, num_screens, mirroring, g_ppumask);
        printf("  BG Palettes: ");
        for (int i = 0; i < 16; i++) {
            printf("%02X ", g_ppu_pal[i] & 0x3F);
        }
        printf("\n");
        printf("  Kirby: X=%d Y=%d\n", g_ppu_oam[3], g_ppu_oam[0]);
    }
}
