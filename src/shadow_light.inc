// SPDX-License-Identifier: GPL-3.0-or-later
// How much light a surface keeps under the shadows. Compiled into the Metal shader text (sunlight in
// viewer.mm) and, as plain C++, into sun_shadow.hpp and tests/sun_shadow.cpp.
OPENBF42_SHADOW_LIGHT(
// `shade` where the sun is wholly shut out, 1 in full sun. A face that takes the sun gets things'
// shadows (objectsLit, 0 shadowed to 1 lit) and the clouds' (overhead, the same); one turned away gets
// only the clouds': its own shade is already there, and a thing's shadow on it would darken it twice,
// but under a cloud the whole ground is darker (0.15.0: skipping it left the turned-away slopes
// bright in the triangles' shapes).
inline float shadowLightShare(bool facesSun,float objectsLit,float overhead,float shade){
    float share=(facesSun?objectsLit:1.f)*overhead;
    return shade+(1.f-shade)*share;
}
)
