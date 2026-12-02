// SPDX-License-Identifier: GPL-3.0-or-later
// Throwaway spike: the Bink menu-movie decoder is not built for iOS yet, so
// every movie reports itself as unavailable.
#include "front_movie_codec.h"
#include <stddef.h>
struct BFMovieDecoder* bfmovie_create(unsigned w,unsigned h,uint32_t tag,const uint8_t flags[4]) {
    (void)w;(void)h;(void)tag;(void)flags;return NULL;
}
void bfmovie_destroy(struct BFMovieDecoder* d) { (void)d; }
int bfmovie_frame(struct BFMovieDecoder* d,const uint8_t* p,int n,int key,uint8_t* rgba) {
    (void)d;(void)p;(void)n;(void)key;(void)rgba;return -1;
}
