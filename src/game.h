#ifndef GAME_H
#define GAME_H
#include <stdint.h>
#define VW 640
#define VH 360
/* أزرار DualShock 4 (نفس قيم scePad) */
#define B_OPTIONS 0x00000008u
#define B_UP      0x00000010u
#define B_RIGHT   0x00000020u
#define B_DOWN    0x00000040u
#define B_LEFT    0x00000080u
#define B_L2      0x00000100u
#define B_R2      0x00000200u
#define B_L1      0x00000400u
#define B_R1      0x00000800u
#define B_TRI     0x00001000u
#define B_CIRCLE  0x00002000u
#define B_CROSS   0x00004000u
#define B_SQUARE  0x00008000u

int  game_init(void);                                   /* تحميل الملفات، يرجع 0 عند النجاح */
void game_update(uint32_t buttons, int lx, int ly);     /* خطوة 60Hz. lx/ly: -128..127 */
void game_draw(uint32_t *fb);                           /* VW*VH بصيغة 0xAARRGGBB */
void game_audio_fill(int16_t *out, int frames);         /* ستيريو S16 بتردد 48000 */

/* تنفّذها المنصة */
unsigned char *plat_load(const char *path, long *size); /* malloc، أو NULL */
void plat_save(const char *path, const void *data, long size);
#endif
