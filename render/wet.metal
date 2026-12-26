// ---------------------------------------------------------------- light under water. One set of rules for the ground, for things, for the surface from below, for the open water
// behind them and for all that is drawn later: so at a distance they all meet the same colour, and no line is left. `g.wet` says which water the eye is in, if any.

// A metre of water drinks some of the light and sends some of it elsewhere, each colour in its own measure. `takes`: what a look loses by both. `falls`: what light from above loses on
// its way down, which is less, as most of what is sent elsewhere still goes down. `clear`: how many metres one can see. `deep`: metres under the surface.
struct InWater { float3 color, takes, falls; float sends, clear, deep; };
static InWater in_water(float3 color, float clear, float deep) {
    InWater w;
    // Every water drinks red first, then green. The rest is what gives it its colour.
    const float3 drinks = (0.5 + 0.5 * pow(saturate(1 - color / max(max3(color), 1e-3)), 1.35)) / clear + float3(0.22, 0.020, 0.008);
    w.color = color; w.clear = clear; w.deep = deep; w.sends = 2.5 / clear;
    w.takes = drinks + w.sends;
    w.falls = sqrt(drinks * (drinks + 0.256 * w.sends));
    return w;
}
// Light that was sent only a little off its way still draws the shape of a thing. So up to a third of `clear` things keep more than half of their contrast, at two thirds they are dark
// shapes in the colour of the water, and at `clear` metres a twentieth is left: as if the way were shorter at first and longer then.
static float water_way(InWater w, float path) { return path * pow(path / w.clear, 0.4); }
// What is left of a thing behind that much water.
static float3 water_left(InWater w, float path) { return exp(-w.takes * water_way(w, path)); }

// Down there the sun stands higher than above.
static float3 water_sun_way(constant Globals &g) {
    const float3 s = g.sun_dir.xyz;
    return normalize(float3(s.x / 1.333, sqrt(max(1 - (1 - s.y * s.y) / 1.777, 0.05)), s.z / 1.333));
}
// How much of the sunlight still comes straight from the sun this deep: it makes shadows, beams and nets of light. The rest comes evenly from above.
static float water_straight(InWater w, float3 to_sun) { return exp(-1.9 * w.deep / (w.clear * to_sun.y)); }

// How much light goes on by the angle whose cosine is `c`, after Henyey and Greenstein. 1 is even. `ahead`: 0 to all sides alike, near 1 almost straight on.
static float water_sent(float ahead, float c) { const float x = 1 + ahead * ahead - 2 * ahead * c; return (1 - ahead * ahead) / (x * sqrt(x)); }
// The light that the water sends to the eye against `d`: brightest around the sun, brighter from above than from below. Light that was sent on many times comes from everywhere, so the
// deeper, the evener. `beams`: how much of the sun gets into this look, 1 is usual.
static float3 water_sends(constant Globals &g, InWater w, float3 d, float beams) {
    const float3 open = sky_light_on(g, float3(0, 1, 0), g.top.rgb * 0.55 + g.horizon.rgb * 0.45), glow = mix(float3(luma(open)), open, 0.55);
    const float still = exp(-0.1 * w.sends * w.deep);
    float3 light = w.color * glow * (2.5 * (0.4 + 0.6 * water_sent(0.5 * still, d.y)));
    if (g.sun_dir.w > 0 && g.sun_dir.y > 0) {
        // Around the sun it is nearly white: that light was turned aside only once and has not taken on the colour of the water.
        const float c = dot(d, water_sun_way(g));
        const float3 pale = mix(w.color, float3(max3(w.color)), 0.75);
        light += g.sun_color.rgb * (2.2 * g.sun_dir.y * beams) * (w.color * (0.35 + 0.35 * water_sent(0.55 * still, c)) + pale * (0.15 * water_sent(0.8 * still, c)));
    }
    return light;
}
// How much of that `path` metres of water hold, from the depth of the eye on. Upwards it gets brighter on the way, downwards darker.
static float3 water_holds(InWater w, float3 d, float path) {
    const float3 by = max(w.takes - w.falls * d.y, w.takes * 0.3);
    return exp(-w.falls * w.deep) * w.takes * (1 - exp(-by * water_way(w, path))) / by;
}

// For whatever is lit, wherever it is. `left`: how much of each colour of the daylight gets there. `straight`: how much of the sun still comes straight. `wide`: half of how wide the
// edge of a shadow is there, in metres for each metre between that place and the thing that throws it. In air 1, 1 and 0.
struct Daylight { float3 left; float straight, wide; };
static Daylight water_day(constant Globals &g, float3 at) {
    if (g.wet[0].w <= 0 || at.y >= g.wet[1].x) return Daylight { float3(1), 1, 0 };
    const InWater w = in_water(g.wet[0].rgb, g.wet[0].w, g.wet[1].x - at.y);
    const float straight = water_straight(w, water_sun_way(g));
    return Daylight { exp(-w.falls * w.deep), straight, 0.3 * (1 - straight) };
}
// Lamps down there have no way from the surface behind them, only the one from the lamp: what is left of each colour after `far` metres.
static float3 water_lamp(constant Globals &g, float far) { return g.wet[0].w <= 0 ? float3(1) : exp(-in_water(g.wet[0].rgb, g.wet[0].w, 0).falls * far); }
// For what is drawn after the water and has the light in front of it from air_front: how much of each colour is left `far` metres away, next to the one of which most is.
static float3 water_tints(constant Globals &g, float far) {
    if (g.wet[0].w <= 0) return 1;
    const float3 left = water_left(in_water(g.wet[0].rgb, g.wet[0].w, 0), far);
    return left / max(max3(left), 1e-12);
}
