// Native test: render N seconds of a cart's music (pattern P) to raw s16 mono.
// Built twice by audiocmp.sh: with the current synth and with upstream's, then compared.
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "cart.h"
#include "PicoRam.h"
#include "Audio.h"
int main(int argc, char** argv) {
    Cart cart(argv[1], "");
    if (cart.LoadError.size()) { fprintf(stderr, "%s\n", cart.LoadError.c_str()); return 1; }
    PicoRam* mem = new PicoRam();
    mem->Reset();
    memcpy(mem->data, &cart.CartRom, sizeof(cart.CartRom));
    Audio audio(mem);
    int rate = 22050;
#ifdef HAVE_RATESHIFT
    if (getenv("F08_RATESHIFT")) { audio.setRateShift(1); audio.resetAudioState(); rate = 11025; }
#endif
    audio.api_music(atoi(argv[2]), 0, 0);
    int secs = atoi(argv[3]);
    static int16_t buf[512];
    FILE* f = fopen(argv[4], "wb");
    for (int i = 0; i < secs * rate / 512; i++) {
        if (argc > 5 && i == 20) audio.api_sfx(atoi(argv[5]), -1, 0, 0);
        audio.FillMonoAudioBuffer(buf, 0, 512);
        fwrite(buf, 2, 512, f);
    }
    fclose(f);
    return 0;
}
