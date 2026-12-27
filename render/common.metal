// What all shaders share. The files are joined in the order common, sky, trace, soft, shaders. SDL's binding order: uniform buffers first, then storage buffers;
// a texture and its sampler share a number.
#include <metal_stdlib>
using namespace metal;

struct Globals {
    float4x4 clip;       // world to clip. First, so that depth-only passes can push just a matrix
    float4x4 view;       // world to camera
    float4x4 unproject;  // clip to camera
    float4 eye;          // w = 1: the camera's place. w = 0: the direction towards a flat camera
    float4 size;         // pixels, 1 / pixels
    float4 top;          // w: how many clouds there are, or how bright the picture of the sky is
    float4 horizon;      // w: metres until half hidden in fog, 0 is none
    float4 ground;       // w: how many lux 1.0 stands for, see `Frame.unit`
    float4 sun_dir;      // where the light comes from. w: 0 without a sun, else how much more soft light the sky gives than it looks like
    float4 sun_color;    // w: how far clouds or picture are turned to the left
    uint4 counts;        // suns, other lamps, cascades, what is over the sky: OVER_CLOUDS, OVER_PICTURE or nothing
    uint4 tiles;         // columns and rows of the lamp tiles, depth bins, and as a float what everything that glows is multiplied with
    float4 air;          // what clear air takes from light per metre at height 0, see `Aired`; 1 when it takes more of the blue than of the red; the height over which fog thins out, 0 is never
    // From here on written by gpu.c.
    float4 level[6];     // the grids of light probes, fine to coarse: the place of the first probe, and the distance between two
    uint4 field;         // grids in use, lights for them, rays per probe, bounces done so far
    int4 turned[6];      // per grid: where in its tiles the first probe is kept, so that a grid can move without moving what it holds
    float4 shift;        // how far this picture is moved, in clip units; how much finer textures are read; how the patterns are turned, 0 to 1
    float4 share;        // pixels of this picture per pixel of the finished one; 1 or 2 in turn for the quick way (see fs_quick); which pixel of each 2 by 2 that looks at
    uint4 many;          // objects, room for members of swarms or 0 (see many.metal), 1 while wind moves some of them, things that light their surroundings (see Shine in trace.metal)
    float4 wet[2];       // of the water that the eye is wholly in: its colour, and how many metres one can see, 0 in air; how high its surface is, and how far that is above the eye
    float4 lamplight;    // what the haze above sends back of the light of streets and windows
    float4 pictured[9];  // the soft light of the picture of a sky, see `pictured_light`. w of the first two: how far it is turned, as cosine and sine
};
// What everything that glows by itself is multiplied with, see `Frame.glow`.
static float glow_by(constant Globals &g) { return as_type<float>(g.tiles.w); }
struct Material {
    float4 color;
    float4 glow;         // w: cutoff
    float4 surface;      // metallic, roughness, has a normal map, two-sided
};
constant uint DRAWN = 61;                                    // the same place: painted in two tones instead of lit, see drawn.metal
constant uint LEAF = 62;                                     // in `what` of fs_thing, in place of how metallic: light falls through it, and `glow` says how much
constant uint IN_CROWN = 59;                                    // the same for a leaf of a tree, of which there are many one behind the other
constant uint LOOSE = 58;                                    // the same for loose ground, see `loose_shine`
constant uint CLOTH = 60;                                    // the same for cloth, which also throws shadow on itself
struct Instance { float4 world[3]; float4 normal[3]; float4 params; };  // normal[i].w: colour. params: metallic, roughness, glow, alpha, above 1 for cloth: how much light falls through it
struct Lamp { float4 place; float4 color; float4 dir; float4 extra; };  // place.w: range. color.w: kind. dir.w: cos of the edge. extra: cos inside, first shadow or -1, place in the soft shadows or 0
struct Shadow { float4x4 clip; float4 rect; float4 info; };             // rect: scale and offset in its picture. info.x: size of one texel, at 1 m for lamps; info.y: which picture; info.z: for the sun, metres from depth 0 to 1
struct Segment { float4 a; float4 b; float4 color; };                   // a.w: width in pixels

struct VIn {
    float3 place [[attribute(0)]];
    float3 normal [[attribute(1)]];
    float2 uv [[attribute(2)]];
    float4 tangent [[attribute(3)]];
};

constant uint INDEX = 0x3fffffff;

static float3 to_world(constant Instance &i, float3 p) {
    float4 q = float4(p, 1);
    return float3(dot(i.world[0], q), dot(i.world[1], q), dot(i.world[2], q));
}
static float max3(float3 c) { return max(c.r, max(c.g, c.b)); }

struct Surface {
    float4 at [[position]];
    float3 world;
    float3 normal;
    float4 tangent;
    float2 uv;
    float3 color [[flat]];
    float4 params [[flat]];
    uint item [[flat]];  // which instance
    float3 own;          // the place on the thing itself, in metres, for what is uneven in it. 0: nothing is
};
// A corner of the one triangle that covers the whole picture.
struct Full { float4 at [[position]]; float2 ndc; };
