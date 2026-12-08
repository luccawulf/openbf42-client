// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.0): what the Swift volume (vision_replay.swift) calls in the app.
// The terrain comes from the game files imported into Documents/Data; the recording is a
// BattleView file (Skandia's bfstats, MIT) read by src/replay_recording.hpp.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct OBRMap OBRMap;
typedef struct OBRReplay OBRReplay;
// side: the heights' grid (0.22.8: at least the side asked for, with the colour map's cells on grid lines);
// atlasSide (0.22.8): the pixels the ground's pictures keep a cell (see openbf42ReplayMapGround).
typedef struct {uint32_t side;float worldSize,waterLevel,minHeight,maxHeight;uint32_t atlasSide;} OBRMapInfo;
// kind: 0 soldier, 1 ground vehicle, 2 aircraft, 3 ship. team 0 with occupied 0: an empty vehicle.
// health: hit points over the most it can have, 0..1, or -1 when unknown (0.22.5).
// model: index into the recording's model keys (openbf42ReplayModelKey), -1 for none (0.22.6).
// hp: absolute hit points (0.22.7), -1 when unknown.
// entered: a player ever entered or crewed it (0.22.7); 0 for an object nobody used (a parked vehicle).
// camera: 1 for a player's spectator camera while they look through it (0.22.9), drawn as a camera.
typedef struct {float x,y,z,qx,qy,qz,qw;int32_t team,kind,pid,occupied;uint32_t object;float health;int32_t model;float hp;int32_t entered,camera;} OBRMarker;
typedef struct {float x,y,z;int32_t team;uint32_t id;} OBRFlag;
typedef struct {float x,y,z,dx,dy,dz;double t;} OBRShot;
// A player drawn at t: the object (a marker) they are shown on and their place among its crew, 0 first.
typedef struct {int32_t pid;uint32_t object;int32_t order;} OBRRider;

// 1 when the mod is installed and holds the level's archive.
int openbf42ReplayMapAvailable(const char* mod,const char* level);
// Heights resampled to gridSide x gridSide; NULL with a message in error when it cannot be built.
// hd != 0: the HD Remaster texture archives (Documents/HD Textures) for this map only (0.22.6).
OBRMap* openbf42ReplayLoadMap(const char* mod,const char* level,uint32_t gridSide,int hd,char* error,int errorSize);
void openbf42ReplayMapInfo(const OBRMap* map,OBRMapInfo* info);
const float* openbf42ReplayMapHeights(const OBRMap* map);  // side², row-major by z, metres
void openbf42ReplayFreeMap(OBRMap* map);

// The ground (0.22.8), in place of 0.22.7's one colour atlas: the level's colour map in chunks of its terrain cells
// (cells a side: the heightmap's side / 64), each with its own picture at up to the files' own size (tileSide pixels a
// cell) and its piece of the terrain mesh in table metres (uv0 across the picture, uv1 across the whole map, both with
// image rows top first). A chunk whose picture is 1 x 1 is the flat green of the cells the files have no tile for.
// The game draws colour x detail x 2 with the level's detail texture repeating every 16 m (detailRepeat times across
// uv1). The pictures hold memory until the map is freed.
typedef struct {uint32_t cells,chunks,tileSide,largestTile,tiles,missing;float cellMetres,detailRepeat;} OBRGroundInfo;
typedef struct {uint32_t x0,z0,x1,z1,width,height,vertexCount,indexCount;} OBRGroundChunk;
void openbf42ReplayMapGround(const OBRMap* map,OBRGroundInfo* info);
void openbf42ReplayMapGroundChunk(const OBRMap* map,int chunk,OBRGroundChunk* out);
const uint8_t* openbf42ReplayMapGroundPixels(const OBRMap* map,int chunk);  // width x height RGBA, row 0 at z0
const float* openbf42ReplayMapGroundPositions(const OBRMap* map,int chunk); // 3 per vertex
const float* openbf42ReplayMapGroundNormals(const OBRMap* map,int chunk);   // 3 per vertex
const float* openbf42ReplayMapGroundUVs(const OBRMap* map,int chunk);       // 2 per vertex
const float* openbf42ReplayMapGroundUV1s(const OBRMap* map,int chunk);      // 2 per vertex
const uint32_t* openbf42ReplayMapGroundIndices(const OBRMap* map,int chunk);
const uint8_t* openbf42ReplayMapGroundDetail(const OBRMap* map,uint32_t* width,uint32_t* height); // RGBA; NULL when none

// The level's buildings, walls and trees (0.22.3): one batch per texture and material state, in table
// metres (x - half the world, y above the lowest ground, -(z - half the world)), front faces outward.
typedef struct {uint32_t vertexCount,indexCount;int32_t texture,alphaTest,twoSided,transparent;float alphaRef;} OBRBatchInfo;
int openbf42ReplayMapBatchCount(const OBRMap* map);
void openbf42ReplayMapBatchInfo(const OBRMap* map,int batch,OBRBatchInfo* info);
const float* openbf42ReplayMapBatchPositions(const OBRMap* map,int batch); // 3 per vertex
const float* openbf42ReplayMapBatchNormals(const OBRMap* map,int batch);   // 3 per vertex
const float* openbf42ReplayMapBatchUVs(const OBRMap* map,int batch);       // 2 per vertex
const uint32_t* openbf42ReplayMapBatchIndices(const OBRMap* map,int batch);
// Each vertex's place in the lightmap atlas (0.22.6), 2 per vertex, image rows top first.
const float* openbf42ReplayMapBatchUV1s(const OBRMap* map,int batch);
// A swaying tree batch's sway (0.22.8), 8 floats per vertex (src/replay_statics.hpp TreeSwayIn): the move at the full
// range (table metres, 3), the rate (radians a second), the tree's origin (table metres, 3), the phase. NULL for the
// other batches; a leaf-card batch always has it (no move when its tree does not sway).
const float* openbf42ReplayMapBatchSways(const OBRMap* map,int batch);
// A batch of leaf cards (0.22.8: TreeMesh sprites): per vertex the corner's offset right and up of the card's centre
// (metres, 2 floats). The positions already stand each card at its corners facing the table's +z, so a card shows
// even without the material that turns it to the viewer. NULL for the other batches.
const float* openbf42ReplayMapBatchCards(const OBRMap* map,int batch);
// The level's building lightmaps in one grey RGBA atlas, side x side; NULL when the level has none.
const uint8_t* openbf42ReplayMapLightmap(const OBRMap* map,uint32_t* side);
// The level's fog (0.22.7): linear from start to end metres, in its colour (0..1).
void openbf42ReplayMapFog(const OBRMap* map,float* start,float* end,float* red,float* green,float* blue);
// The CTF flag icons from the game files (0.22.7): team 1 or 2; carrier 0 the map's flag (flag_<nation>),
// 1 the one the game shows its carrier (Icon_flag_<nation>). RGBA, NULL when the level has none.
const uint8_t* openbf42ReplayMapFlagIcon(const OBRMap* map,int team,int carrier,uint32_t* width,uint32_t* height);
int openbf42ReplayMapTextureCount(const OBRMap* map);
const uint8_t* openbf42ReplayMapTexture(const OBRMap* map,int texture,uint32_t* width,uint32_t* height); // RGBA
// Its cut-out mask (colour = alpha), or NULL when the texture is opaque throughout. 0.22.8: made when first asked for.
const uint8_t* openbf42ReplayMapTextureMask(const OBRMap* map,int texture,uint32_t* width,uint32_t* height);
// 1 when some pixel of the texture is not opaque (0.22.8), without making its mask.
int openbf42ReplayMapTextureHasAlpha(const OBRMap* map,int texture);
// Letting go of a picture once RealityKit has made its own copy (0.22.8), so the build holds one copy of each, not
// two. Its getter then answers NULL; a released texture has no mask either (only the unlit fallback needs one).
void openbf42ReplayMapReleaseGroundPixels(OBRMap* map,int chunk);
void openbf42ReplayMapReleaseGroundDetail(OBRMap* map);
void openbf42ReplayMapReleaseTexture(OBRMap* map,int texture);
void openbf42ReplayMapReleaseLightmap(OBRMap* map);
// The app's memory now (bytes: the system's phys_footprint), for the build's peak in the log (0.22.8).
uint64_t openbf42ReplayFootprint(void);
// The level's water: its first texture (NULL when it has none), how many metres one copy covers, and its deep colour.
const uint8_t* openbf42ReplayMapWaterTexture(const OBRMap* map,uint32_t* width,uint32_t* height);
void openbf42ReplayMapWaterLook(const OBRMap* map,float* tile,float* red,float* green,float* blue);
// The Enhanced water's waves (0.22.6): the app's wave tile as a normal map, side x side RGBA, repeating.
const uint8_t* openbf42ReplayMapWaterNormals(const OBRMap* map,uint32_t* side);

OBRReplay* openbf42ReplayOpen(const char* path,char* error,int errorSize);
double openbf42ReplayDuration(const OBRReplay* replay);
const char* openbf42ReplayLevel(const OBRReplay* replay);
const char* openbf42ReplayMod(const OBRReplay* replay);
int openbf42ReplayMarkers(const OBRReplay* replay,double t,OBRMarker* out,int max);
int openbf42ReplayFlags(const OBRReplay* replay,double t,OBRFlag* out,int max);
const char* openbf42ReplayFlagName(const OBRReplay* replay,uint32_t id); // "" when unknown
int openbf42ReplayRiders(const OBRReplay* replay,double t,OBRRider* out,int max);
// A player's spectator camera as RefractorForge draws a collaborator's camera (0.22.9, src/replay_spectator.hpp):
// part 0 the camera, 1 its see-through cone, 2 the cone's outline; in metres at scale 1, in the table's frame
// (looking down -z). Returns the vertex count (positions and normals 3 floats each); the data lives for the app.
int openbf42ReplaySpectatorMesh(int part,const float** positions,const float** normals,const uint32_t** indices,int* indexCount);
// Its size on the table, in map metres, for the table's metres per map metre: steady on screen, 3.3 to 30.8 m.
float openbf42ReplaySpectatorScale(float tableMetresPerMapMetre);
// Every player the round names (0.22.3), for the labels above soldiers and vehicles.
int openbf42ReplayPlayerCount(const OBRReplay* replay);
int32_t openbf42ReplayPlayerAt(const OBRReplay* replay,int index);     // pid
const char* openbf42ReplayPlayerName(const OBRReplay* replay,int32_t pid); // "" when unknown
void openbf42ReplayTickets(const OBRReplay* replay,double t,int32_t* team1,int32_t* team2);
int openbf42ReplayShots(const OBRReplay* replay,double t0,double t1,OBRShot* out,int max);
// 0.22.5: the round's mode (the level's script name, e.g. "conquest.con", "ctf", "objectivemode").
const char* openbf42ReplayMode(const OBRReplay* replay);
// Reads the mode's scoring and words the radio calls from the game's own text files (the mod's data);
// call once the map is built. Without it the scores use the game's defaults and radio calls show by number.
void openbf42ReplayPrepare(OBRReplay* replay,const char* mod,float worldSize);
typedef struct {int32_t pid,team,kills,deaths,captures,objectives,teamKills,total;} OBRScoreRow;
typedef struct {int32_t players,kills,deaths,captures,objectives,total;} OBRTeamScore;
// Ranked rows (best first) and teams[0..2] (1 Axis, 2 Allies; 0 unused).
int openbf42ReplayScoreboard(const OBRReplay* replay,double t,OBRScoreRow* rows,int max,OBRTeamScore* teams);
// The battle log's last n lines up to t (kind: 0 chat, 1 server, 2 kill, 3 team kill, 4 capture,
// 5 objective, 6 radio); read each line's text by index until the next call.
typedef struct {double t;int32_t kind,pid,team;} OBRLogLine;
int openbf42ReplayLog(const OBRReplay* replay,double t,int n);
void openbf42ReplayLogLine(const OBRReplay* replay,int index,OBRLogLine* line);
const char* openbf42ReplayLogText(const OBRReplay* replay,int index);

// Capture the Flag (0.22.7). state: 0 home, 1 carried by carrier, 2 dropped. placed: x,y,z (BF metres)
// say where it stands; when 0 it hangs from carrier, or lies where lastCarrier was at since.
typedef struct {float x,y,z;int32_t team,state,carrier,lastCarrier,placed;double since;} OBRCtfFlag;
int openbf42ReplayCtfActive(const OBRReplay* replay);
int openbf42ReplayCtfFlags(const OBRReplay* replay,double t,OBRCtfFlag* out,int max);
int32_t openbf42ReplayCtfCarrying(const OBRReplay* replay,int32_t pid,double t); // the flag's team, 0 none
// Players who used the radio in (t - window, t] and what they said; read by index until the next call.
int openbf42ReplayRadioSaid(const OBRReplay* replay,double t,double window);
int32_t openbf42ReplayRadioSaidPid(const OBRReplay* replay,int index);
const char* openbf42ReplayRadioSaidText(const OBRReplay* replay,int index);
// Effects starting in [t0, t1): kind 0 explosion, 1 destroyed vehicle, 2 cannon smoke (with direction).
typedef struct {double t;int32_t kind;float x,y,z,dx,dy,dz;} OBREffect;
int openbf42ReplayEffects(const OBRReplay* replay,double t0,double t1,OBREffect* out,int max);
// The models the recording needs (0.22.6): "vehicle:<template>" or "soldier:<template>:<kit>", lower case.
int openbf42ReplayModelKeyCount(const OBRReplay* replay);
const char* openbf42ReplayModelKey(const OBRReplay* replay,int index);
// 0.22.7, for the game's effects and projectiles: every shot in time order (BF world coordinates, the
// firing object's net id, the weapon template), and any object's pose and velocity at t.
typedef struct {double t;float x,y,z,dx,dy,dz;uint32_t object;int32_t pid;} OBRShotInfo;
int openbf42ReplayShotCount(const OBRReplay* replay);
void openbf42ReplayShotAt(const OBRReplay* replay,int index,OBRShotInfo* shot);
const char* openbf42ReplayShotWeapon(const OBRReplay* replay,int index);
typedef struct {float x,y,z,qx,qy,qz,qw;} OBRPose;
int openbf42ReplayObjectPose(const OBRReplay* replay,uint32_t object,double t,OBRPose* pose);         // 0 when it has none
int openbf42ReplayObjectVelocity(const OBRReplay* replay,uint32_t object,double t,float* vx,float* vy,float* vz);
void openbf42ReplayFree(OBRReplay* replay);

// The camera window (0.22.9, vision_replay_eyes.swift; the maths in src/replay_camera.hpp, tests/replay_camera.cpp).
// Vectors and rotations in the table's frame (metres: BF x, y above the map's lowest ground, -z), as the markers.
typedef struct {float x,y,z;} OBRVec3;
typedef struct {float x,y,z,w;} OBRQuat;
// Where a player sits at t: seat, the object he controls (his body on foot, the vehicle he drives, or a seat of its
// own); root, the vehicle it belongs to (seat itself on foot and for a driver); seatTemplate, the seat's template
// as recorded, lower case. 0 when he is not on the battlefield then.
typedef struct {uint32_t seat,root;char seatTemplate[64];} OBRPlayerSeat;
int openbf42ReplayPlayerSeat(const OBRReplay* replay,int32_t pid,double t,OBRPlayerSeat* out);
// A soldier's eyes at t (body: his body's object, as the markers give it): lift, the eye from his origin along his
// body's own up by his stance (0.65 / 0.12 / -0.7 m, eased over 0.2 s); yaw and pitch, the view's turn off his body
// (radians: the recorded torso twist x 3 and aim pitch x 2.5, laid onto his own rounds within 0.25 s, as Skandia's
// replay viewer does); stance 0 standing, 1 crouching, 2 lying; zoomed, the state's zoom bit (0x20); item, the held
// item (the kit's 1-based index, -1 unknown); bits, the state bits. Returns 0 (a standing eye, no turn) when he has no
// recorded state then.
typedef struct {float lift,yaw,pitch;int32_t stance,zoomed,item,bits;} OBREyeLook;
int openbf42ReplayEyeLook(const OBRReplay* replay,uint32_t body,double t,OBREyeLook* out);
// The level's view distance (game.setViewDistance; 500 when it says nothing), for the far plane.
float openbf42ReplayMapViewDistance(const OBRMap* map);
// The ground under the cameras, kept after the map is freed: the map's heights and its water.
typedef struct OBRCameraGround OBRCameraGround;
OBRCameraGround* openbf42ReplayMapCameraGround(const OBRMap* map);
float openbf42ReplayCameraGroundAt(const OBRCameraGround* ground,float x,float z); // table y of the ground at table x, z
void openbf42ReplayFreeCameraGround(OBRCameraGround* ground);
// The level's sky (init/skyandsun.con's StandardMesh, as the game draws it round its camera), turned by its rotation
// and in the table's handedness: parts, each with its own texture (image rows top first, v down as the game's);
// heightOffset, metres the game raises it over the eye; radius, its furthest vertex from its centre.
typedef struct {int32_t parts;float heightOffset,radius;} OBRSkyInfo;
void openbf42ReplayMapSky(const OBRMap* map,OBRSkyInfo* info);
void openbf42ReplayMapSkyPart(const OBRMap* map,int part,uint32_t* vertexCount,uint32_t* indexCount);
const float* openbf42ReplayMapSkyPositions(const OBRMap* map,int part); // 3 per vertex
const float* openbf42ReplayMapSkyUVs(const OBRMap* map,int part);       // 2 per vertex
const uint32_t* openbf42ReplayMapSkyIndices(const OBRMap* map,int part);
const uint8_t* openbf42ReplayMapSkyTexture(const OBRMap* map,int part,uint32_t* width,uint32_t* height); // RGBA, NULL none
// The lens and the orbit's input: the world's FOV (degrees, vertical), the near planes on foot and in a seat, the
// orbit's first pitch and its turn and tilt per point dragged.
typedef struct {float worldFov,footNear,seatNear,orbitStartPitch,orbitTurn,orbitTilt;} OBRCameraConstants;
void openbf42ReplayCameraConstants(OBRCameraConstants* out);
OBRVec3 openbf42ReplayEyePosition(OBRVec3 origin,OBRQuat body,float lift);
OBRQuat openbf42ReplayViewRotation(OBRQuat body,float yaw,float pitch);
OBRQuat openbf42ReplayLookAt(OBRVec3 eye,OBRVec3 target);
float openbf42ReplayHeadingOf(OBRVec3 forward);
float openbf42ReplayFarPlane(float viewDistance,float fogEnd);
float openbf42ReplayEaseFov(float current,float target,float dt);
float openbf42ReplayZoomFovDegrees(float zoomFov); // a weapon's zoomFov (radians), the world's FOV when it has none
void openbf42ReplayPictureSize(float width,float height,float scale,uint32_t* pixelWidth,uint32_t* pixelHeight);
// The game's chase camera (mode 12; front 1: mode 13), one frame: the eased offset is kept in state (zeroed: starts
// there). anchor: the seat's Camera node (on foot his eye), forward and up the root's, velocity metres a second.
typedef struct {OBRVec3 offset;int32_t ready;} OBRChase;
float openbf42ReplayChaseDistance(int soldier,float radius);
OBRVec3 openbf42ReplayChaseEye(const OBRCameraGround* ground,OBRChase* state,int front,float dt,OBRVec3 anchor,OBRVec3 forward,OBRVec3 up,
                               OBRVec3 velocity,float distance);
// The game's fly-by (on foot: 8 m ahead and 3 aside, renewed 20 m beyond), one frame; now in seconds of real time.
typedef struct {OBRVec3 point,heading;float lead;int32_t valid;double since;} OBRFlyby;
OBRVec3 openbf42ReplayFlybyEye(const OBRCameraGround* ground,OBRFlyby* state,int soldier,double now,OBRVec3 anchor,OBRVec3 forward,
                               OBRVec3 velocity,float radius);
// Skandia's orbit: its base distance, the distance at a zoom, the bounds of pitch and zoom, what it circles and the eye.
float openbf42ReplayOrbitBase(int soldier,float radius);
float openbf42ReplayOrbitDistance(float base,float zoom);
float openbf42ReplayOrbitClampPitch(float pitch);
float openbf42ReplayOrbitClampZoom(float zoom);
float openbf42ReplayOrbitEase(float current,float target,float dt);
OBRVec3 openbf42ReplayOrbitTarget(int soldier,OBRVec3 origin,float radius);
OBRVec3 openbf42ReplayOrbitEye(const OBRCameraGround* ground,OBRVec3 target,float yaw,float pitch,float distance);
#ifdef __cplusplus
}
#endif
