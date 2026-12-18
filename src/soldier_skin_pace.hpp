// SPDX-License-Identifier: GPL-3.0-or-later
// How often a soldier's skin follows his skeleton on the screen (0.28.1). Bending every soldier's skin every frame was
// most of the processor's frame with 63 bots in sight (Operation Game Warden on the iPad Pro 10.5); a soldier a few
// pixels tall looks the same bent every eighth frame. He himself still moves every frame, and so does the skeleton that
// bullets meet: only the shape of his limbs waits.
#pragma once
#include <cstddef>
#include <cstdint>

namespace bf {
// Every how many frames, by his height's share of the picture's height: every frame up close (about 30 m on the iPad),
// every second frame to about 70 m, every fourth to about 170 m, every eighth beyond. Zoomed in, he is bigger.
inline unsigned soldierSkinInterval(float share){return share>=.06f?1:share>=.025f?2:share>=.01f?4:8;}
// Each soldier on his own frame, so that the work is spread evenly over the frames.
inline bool soldierSkinDue(unsigned interval,uint64_t frame,size_t who){return interval<=1||(frame+who)%interval==0;}
}
