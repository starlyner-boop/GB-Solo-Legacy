/* GB Solo Legacy — espace de couleurs OKLab : mélanges et décalages de teinte
 * réguliers à l'œil (interface du lanceur, icônes chromatiques). */
#pragma once

#include <math.h>
#include <stdint.h>

namespace solo {

struct OkLab {
    float l = 0, a = 0, b = 0;
};

inline OkLab to_oklab(uint8_t r8, uint8_t g8, uint8_t b8) {
    auto lin = [](uint8_t v) {
        const float c = v / 255.0f;
        return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
    };
    const float r = lin(r8), g = lin(g8), b = lin(b8);
    const float l = cbrtf(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = cbrtf(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = cbrtf(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    return {0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
            1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
            0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}

inline void from_oklab(const OkLab& c, uint8_t out[3]) {
    auto cube = [](float v) { return v * v * v; };
    const float l = cube(c.l + 0.3963377774f * c.a + 0.2158037573f * c.b);
    const float m = cube(c.l - 0.1055613458f * c.a - 0.0638541728f * c.b);
    const float s = cube(c.l - 0.0894841775f * c.a - 1.2914855480f * c.b);
    const float rgb[3] = {4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s,
                          -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s,
                          -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s};
    for (int i = 0; i < 3; i++) {
        float v = rgb[i] <= 0.0031308f ? rgb[i] * 12.92f : 1.055f * powf(rgb[i], 1.0f / 2.4f) - 0.055f;
        v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
        out[i] = (uint8_t)(v * 255.0f + 0.5f);
    }
}

}  // namespace solo
