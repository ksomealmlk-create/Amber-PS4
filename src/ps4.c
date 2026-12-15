/* منصة PS4 (OpenOrbis): فيديو + يد التحكم + صوت. نعلن واجهات النظام يدوياً لتفادي اختلاف أسماء الترويسات. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

extern int sceVideoOutOpen(int userId, int type, int index, const void *param);
extern void sceVideoOutSetBufferAttribute(void *attr, unsigned pixelFormat, unsigned tilingMode, unsigned aspectRatio,
                                          unsigned width, unsigned height, unsigned pitchInPixel);
extern int sceVideoOutRegisterBuffers(int handle, int startIndex, void *const *addresses, int bufferNum, const void *attr);
extern int sceVideoOutSubmitFlip(int handle, int bufferIndex, unsigned flipMode, long flipArg);
extern int sceVideoOutSetFlipRate(int handle, int rate);
extern int sceKernelAllocateDirectMemory(long searchStart, long searchEnd, unsigned long length, unsigned long alignment,
                                         int type, long *physAddrOut);
extern int sceKernelMapDirectMemory(void **addr, unsigned long length, int prot, int flags, long start, unsigned long alignment);
extern unsigned long sceKernelGetDirectMemorySize(void);
extern int sceKernelUsleep(unsigned int us);
extern unsigned long sceKernelGetProcessTime(void);
extern int scePthreadCreate(void **thread, const void *attr, void *(*entry)(void *), void *arg, const char *name);
extern int sceUserServiceInitialize(const void *params);
extern int sceUserServiceGetInitialUser(int *userId);
extern int scePadInit(void);
extern int scePadOpen(int userId, int type, int index, const void *param);
extern int scePadReadState(int handle, void *data);
extern int sceAudioOutInit(void);
extern int sceAudioOutOpen(int userId, int type, int index, unsigned len, unsigned freq, unsigned param);
extern int sceAudioOutOutput(int handle, const void *ptr);

#define FBW 1920
#define FBH 1080
#define NBUF 3
#define STRIDE 0x800000UL /* 8MB لكل إطار (مضاعف 2MB) */

unsigned char *plat_load(const char *path, long *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return NULL; }
    unsigned char *b = (unsigned char *)malloc((size_t)n + 1);
    if (!b) { fclose(f); return NULL; }
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f); *size = n; return b;
}
void plat_save(const char *path, const void *data, long size) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite(data, 1, (size_t)size, f); fclose(f);
}

static int audioHandle = -1;
static void *audio_thread(void *arg) {
    (void)arg;
    static int16_t buf[1024 * 2];
    for (;;) {
        game_audio_fill(buf, 1024);
        if (sceAudioOutOutput(audioHandle, buf) < 0) sceKernelUsleep(10000);
    }
    return NULL;
}

int main(void) {
    int userId = 0;
    sceUserServiceInitialize(NULL);
    sceUserServiceGetInitialUser(&userId);
    scePadInit();
    int pad = scePadOpen(userId, 0, 0, NULL);

    /* الفيديو */
    int vo = sceVideoOutOpen(0xFF, 0, 0, NULL);
    long phys = 0; void *base = NULL; unsigned long total = STRIDE * NBUF;
    if (sceKernelAllocateDirectMemory(0, (long)sceKernelGetDirectMemorySize(), total, 0x200000, 3, &phys) != 0) return 1;
    if (sceKernelMapDirectMemory(&base, total, 0x33, 0, phys, 0x200000) != 0) return 2;
    void *addrs[NBUF];
    for (int i = 0; i < NBUF; i++) addrs[i] = (char *)base + i * STRIDE;
    static char attr[256] __attribute__((aligned(16)));
    memset(attr, 0, sizeof attr);
    sceVideoOutSetBufferAttribute(attr, 0x80000000u, 1, 0, FBW, FBH, FBW);
    sceVideoOutRegisterBuffers(vo, 0, addrs, NBUF, attr);
    sceVideoOutSetFlipRate(vo, 0);

    game_init();

    /* الصوت */
    sceAudioOutInit();
    audioHandle = sceAudioOutOpen(0xFF, 0, 0, 1024, 48000, 1);
    if (audioHandle >= 0) { void *th = NULL; scePthreadCreate(&th, NULL, audio_thread, NULL, "audio"); }

    static uint32_t frame[VW * VH];
    static uint32_t row[FBW];
    unsigned long next = sceKernelGetProcessTime();
    int cur = 0;
    for (;;) {
        unsigned char pd[512]; memset(pd, 0, sizeof pd);
        uint32_t btn = 0; int lx = 0, ly = 0;
        if (pad >= 0 && scePadReadState(pad, pd) == 0) {
            memcpy(&btn, pd, 4); lx = (int)pd[4] - 128; ly = (int)pd[5] - 128;
        }
        game_update(btn, lx, ly);
        game_draw(frame);

        uint32_t *dst = (uint32_t *)addrs[cur];
        for (int y = 0; y < VH; y++) {
            const uint32_t *s = frame + y * VW;
            for (int x = 0; x < VW; x++) { uint32_t c = s[x]; row[x * 3] = c; row[x * 3 + 1] = c; row[x * 3 + 2] = c; }
            uint32_t *d = dst + (size_t)y * 3 * FBW;
            memcpy(d, row, sizeof row); memcpy(d + FBW, row, sizeof row); memcpy(d + 2 * FBW, row, sizeof row);
        }
        sceVideoOutSubmitFlip(vo, cur, 1, 0);
        cur = (cur + 1) % NBUF;

        next += 16667;
        unsigned long now = sceKernelGetProcessTime();
        if (now < next) sceKernelUsleep((unsigned)(next - now));
        else if (now > next + 100000) next = now;
    }
    return 0;
}
