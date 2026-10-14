#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

int main(void) {
    FILE *f = fopen("Kirby's Adventure (USA).nes", "rb");
    if (!f) {
        printf("Failed to open ROM\n");
        return 1;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 16, SEEK_SET); /* Skip 16-byte iNES header */

    uint8_t *prg = malloc(512 * 1024);
    fread(prg, 1, 512 * 1024, f);
    fclose(f);

    printf("PRG ROM loaded (512KB). Total ROM size: %ld bytes\n", size);

    /* Bank 31 is the last 16KB: offset 512 - 16 = 496KB (0x7C000) */
    /* Addresses 0xC000 - 0xFFFF: Fixed Bank 30 is 0xC000..0xDFFF, Fixed Bank 31 is 0xE000..0xFFFF */
    /* Bank 31 is offset 0x7E000 (32K banks: bank 31 is the last 8K or 16K) */
    /* With MMC3, 512KB / 8KB = 64 banks.
     * Bank 62 ($C000-$DFFF) is at offset 62 * 8192 = 0x7C000.
     * Bank 63 ($E000-$FFFF) is at offset 63 * 8192 = 0x7E000.
     */
    uint8_t *bank31 = prg + 63 * 8192;
    printf("Bank 31 ($E000): first 4 bytes = %02X %02X %02X %02X\n",
           bank31[0], bank31[1], bank31[2], bank31[3]);

    /* Address 0xED55 is in bank 31 at offset 0xED55 - 0xE000 = 0x0D55 */
    uint16_t ed55_off = 0xED55 - 0xE000;
    uint16_t ed65_off = 0xED65 - 0xE000;
    printf("Checking table 0x9C4A in Bank 18/19:\n");
    for (int b = 18; b <= 19; b++) {
        uint8_t *bank = prg + b * 8192;
        /* 0x9C4A - 0x8000 = 0x1C4A */
        printf("Bank %d at 0x1C4A:\n  ", b);
        for (int i = 0; i < 48; i++) {
            printf("%02X ", bank[0x1C4A + i]);
        }
        printf("\n");
    }

    return 0;
}
