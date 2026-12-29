#pragma once
#include <d3d9.h>
#include <cstdint>

#include "camera.h"   // RiderMask
#include "sun.h"

// Photo mode filters (photo_fx.cpp): one post-process over the 3D picture, before the game's 2D drawing.
struct PhotoFxParams {
    float exposure = 1.0f;         // factor (2^stops), Expose() in photo.hlsl
    float punch = 0.0f;            // the game's own Contrast setting, Punch() in photo.hlsl
    float contrast = 1.0f;
    float saturation = 1.0f;
    float vignette = 0.0f;         // 0..1, the race vignette's curve (darker towards the corners)
    float topShade = 0.0f;         // 0..1, the race vignette's top shade
    float matrix[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};   // colour filter rows (rgb weights + offset)
    float grain = 0.0f;            // 0..1
    // focus blur
    int focusMode = 0;             // 0 off, 1 sharp around a point on screen, 2 sharp at a depth (needs the depth buffer)
    float focusAmount = 0.0f;      // 0..1 (how blurred the out-of-focus parts get)
    float focusU = 0.5f, focusV = 0.5f;   // point (0..1 across / down)
    float focusRadius = 0.18f;     // sharp area around the point, in picture heights
    float focusDist = 10.0f, focusRange = 2.0f, nearZ = 0.1f, farZ = 1000.0f;   // depth mode
    float blurRadius = 1.0f;       // blur width, 0.5..3
    // motion blur (picture of earlier frames mixed in)
    float ghost = 0.0f;            // 0..1
    // radial speed blur (zoom streaks out from the focus point)
    float speedBlur = 0.0f;        // 0..1
    // panning motion blur (Forza-style shutter): the rider sharp, the rest smeared along the bike's travel
    bool pan = false;
    float panTan[2] = {1, 1};      // tan(half fov) across / down
    float panHalf[3] = {};         // half the bike's travel during the exposure, view space (inches)
    float panCentre[3] = {};       // rider centre, view space
    float panAxes[3][3] = {};      // ellipsoid axes / radii, view space
    float panRadii[3] = {64, 56, 34};   // those radii (in): along the travel, up, across
    RiderMask panMask = {{0, 0, 0, 1e6f}};   // ground cut and nearby riders (camera.h)
    float panMax = 0.2f;           // longest streak (picture heights)
    float panScreen[2] = {};       // Background Blur: one streak for everything off the rider (uv, whole length)
    float letterbox = 0.0f;        // bar height (0..0.5 of the picture)
    float frame = 0.0f;            // white frame width (picture heights), 0 none
    bool debugDepth = false;       // background test: show the depth buffer
    bool any() const;
};

// Watermark: a small logo in a corner of the picture (drawn after the filters, so it is in the photo).
struct PhotoWatermark {
    int style = 0;            // 0 none, 1 full colour, 2 monochrome
    int logo = 0;             // 0 MTX Mototrax, 1 Better MTX (photo_logo.h)
    int corner = 3;           // 0 top left, 1 top right, 2 bottom left, 3 bottom right
    float letterbox = 0.0f;   // bar height (0..0.5 of the picture): the logo stays inside the picture
    float frame = 0.0f;       // white frame width (picture heights): and inside the frame
};
void PhotoFxWatermark(IDirect3DDevice9* dev, const PhotoWatermark& w);

// Runs the filters on the bound render target (render thread, inside the frame). capture: also copy the filtered
// picture and hand it to photo_save (full resolution of the render target). Returns false if nothing was done.
bool PhotoFxApply(IDirect3DDevice9* dev, const PhotoFxParams& p, bool capture);
// Copies the bound render target as it is (no filters) for a photo. Returns false on failure.
bool PhotoFxCapture(IDirect3DDevice9* dev);
// Frees the GPU resources (device reset, photo mode left).
void PhotoFxRelease();
// Depth for the photo filters: at the start of the world render an INTZ texture (readable depth) replaces the depth
// buffer (without anti-aliasing only); after the world it goes back. End returns the texture with this frame's
// depth, or null (not captured: the motion blur then uses the rider's distance everywhere, focus works on the picture).
// Speed Blur: the readable depth (with stencil) is bound for the world now
bool PhotoFxDepthBound();
void PhotoFxDepthBegin(IDirect3DDevice9* dev);
IDirect3DTexture9* PhotoFxDepthEnd(IDirect3DDevice9* dev);

// Speed Blur while riding (ride_blur.cpp): camera motion blur by reprojection, the rider sharp. Uses this frame's
// depth (PhotoFxDepthBegin / End).
struct RideBlurParams {
    float tan[2] = {1, 1};     // tan(half fov) across / down
    float nearZ = 1, farZ = 1000;
    float toPrev[3][4] = {};   // current view space -> the previous frame's view space (rows, translation last)
    float prevTan[2] = {1, 1}; // the previous frame's tan(half fov)
    float scale = 0.5f;        // exposure time / frame time
    float centre[3] = {};      // rider centre, view space
    float axes[3][3] = {};     // rider ellipsoid axes / radii, view space
    float radii[3] = {96, 88, 48};   // those radii (in): along the travel, up, across
    float riderUv[2] = {0.5f, 0.5f}, riderRadius = 0;   // the rider on screen (uv, picture heights), 0 = not on screen
    RiderMask mask = {{0, 0, 0, 1e6f}};   // ground cut and nearby riders (camera.h)
    float ahead[3] = {0.5f, 0.45f, 0};   // where one rides towards (uv), and how much of the streaks goes there (0..1)
    float maxLen = 0.05f;      // longest streak (picture heights; streaks taper towards it)
    int quality = 0;           // 0 normal (6 x 4 taps), 1 fewer taps (4 x 3); the size is fixed (about 270 rows)
};
// Redirect: at the start of the world the game's render target is swapped for a texture (no anti-aliasing only);
// PhotoFxRideBlur then writes the blurred picture to the game's target, PhotoFxSceneEnd puts it back unchanged (call
// it every frame before the 2D: a no-op when nothing is redirected). Begin is false when not redirected.
bool PhotoFxSceneBegin(IDirect3DDevice9* dev);
// The game brightness (factor, 1 = none) for the redirect's last pass to multiply in; false (and nothing kept) if the
// world isn't redirected this frame, so the caller blends it itself.
bool PhotoFxDeferBrightness(float factor, float punch = 0);
// The game brightness on the bound target when the world wasn't redirected (anti-aliasing): a copy, then one pass. False if
// it couldn't (nothing drawn).
bool PhotoFxExpose(IDirect3DDevice9* dev, float factor, float punch = 0);
void PhotoFxSceneEnd(IDirect3DDevice9* dev);
// The particle layer (1.5.1): a particle draw between Begin and End goes into its own see-through texture, against the
// world's depth, and is laid over the picture after the streaks. additive: the draw adds light (blend ONE). Begin is false when
// this frame has no streaks to keep it out of (then draw as usual, without End).
bool PhotoFxParticlesBegin(IDirect3DDevice9* dev, bool additive);
void PhotoFxParticlesEnd(IDirect3DDevice9* dev);
// Realistic Lighting (lighting.cpp): the pass over the world's picture (PS_Relight), on whatever the world was drawn into.
// Riders' and bikes' pixels stay as they are. After PhotoFxDepthEnd. False if it couldn't.
// view: the camera, for the water (water.h) and the wheel tracks (tracks.h), drawn into the same light.
// a state block put away and back, counted (background tests: how long that takes)
void SbCapture(IDirect3DStateBlock9* s);
void SbApply(IDirect3DStateBlock9* s);
double SbMs(int& times);   // since the last call
struct RelightParams {
    float riderShade = 0.9f;   // how much of the world's shadows counts on the riders (PS_SunRider)
    float toSun[3], sun[3], sky[3], up[3]; float tanX = 1, nearZ = 1, farZ = 1000, relief = 1; SunView rays; CamView view; float shadeDir[3] = {}, shade = 0; bool water = true, tracks = true, lite = false, plain = false, onlyTracks = false; float ao = 0, floor = 0; };   // directions in view space; ao: ambient occlusion 0..1; shadeDir: to the painted sun (world), shade: how much its shadows count 0..1
bool PhotoFxRelight(IDirect3DDevice9* dev, const RelightParams& p);
// plain: Surface Detail has the bumps and the shine; onlyTracks: Classic lighting, nothing without wheel tracks in the picture.
float PhotoFxArena(const float at[3]);   // how much of a floodlight's pool lies there 0..1 (0: no arena)
bool PhotoFxRiderLit();   // the riders had the sun, its shadows and the pockets place by place in the last picture (PS_SunRider)
float PhotoFxPocket(const float at[3], const float toSun[3]);   // the light through the leaves there 0..1 (the place's look)
// lite: the water's reflections and the beams looked for in fewer steps (the 60 fps guard's first step); never smaller.
// The place's own light and air from now on (looks.h), null = none.
struct PlaceLook;
void PhotoFxLook(const PlaceLook* look);
// Extra Dirt (dirt.cpp): textured triangles in the world, into the particle layer while the world's depth is bound.
struct DirtVertex { float p[3]; D3DCOLOR c; float u, v; };
void PhotoFxDirtDraw(IDirect3DDevice9* dev, const DirtVertex* v, int tris, IDirect3DTexture9* tex, const D3DMATRIX& view, const D3DMATRIX& proj);
// Sun Rays (sun.cpp). Cover: a square of 2r pixels in the sky's depth, not visible (for an occlusion query). Flares: added light, over
// everything. Probe: the picture's colours at w x h places (uv, -1 = none), a >= 128 where there is sky; with uv it starts one,
// without it asks: 0 none under way, 1 not ready yet, 2 the colours are in out. which: 0 the sun's, 1 the ground's (dirt.cpp), 2 the sky's and the horizon's (water.cpp), 3 the depth instead of colours: r * 256 + g of 65535 = 4096 inches (fog.cpp).
struct FlareVertex { float x, y, z, rhw; D3DCOLOR c; float u, v; };
void PhotoFxSunCover(IDirect3DDevice9* dev, float x, float y, float r);
void PhotoFxFlareDraw(IDirect3DDevice9* dev, const FlareVertex* v, int tris, IDirect3DTexture9* tex);
constexpr int kProbeDepth = 3;
int PhotoFxSunProbe(IDirect3DDevice9* dev, const float (*uv)[2], int w, int h, uint32_t* out, int which = 0);
// Smooth Edges (Advanced Display, [Display] SmoothEdges): FXAA on the world picture, before the HUD. It rides on the
// redirect above: in the Speed Blur's one composite pass, or in place of the plain copy when the frame isn't blurred.
bool PhotoFxSmoothEdges();
// Race vignette (vignette.cpp): darkens the 3D picture's sides (photo mode's vignette) and / or its top, strengths 0..1,
// on the game's target before the HUD. Want: this frame's, before the last pass, which draws it if there is one (Done); else call
// PhotoFxVignette after PhotoFxSceneEnd.
void PhotoFxVignetteWant(float sides, float top);
bool PhotoFxVignetteDone();
void PhotoFxVignette(IDirect3DDevice9* d, float sides, float top);
// First person's glass (lens.cpp): fringe at the corners (uv), n specks of xy uv, z radius, w cover.
void PhotoFxLens(IDirect3DDevice9* d, float fringe, const float* specks, int n);
// Drops on the camera (rain_lens.cpp): where (uv), radius (picture heights), how many times as long, the way it runs (y down), cover, a random number.
struct RainDrop { float x, y, r, longer, dx, dy, a, seed; };
void PhotoFxRain(IDirect3DDevice9* d, const RainDrop* drops, int n);
// marks (background tests, may be null): two timestamp queries issued after the shrink and after the streaks.
bool PhotoFxRideBlur(IDirect3DDevice9* dev, const RideBlurParams& p, IDirect3DQuery9* const* marks = nullptr);