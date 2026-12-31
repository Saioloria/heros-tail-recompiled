#include "shaders.h"

#include <stdio.h>
#include <string.h>

#include "nv2a.h"
#include "water.h"

/* Register combiners: up to eight stages that mix registers, then a final one.
 * An input byte is register | alpha << 4 | mapping << 5. */

enum {
    STAGE_NONE, STAGE_PROJECT_2D, STAGE_PROJECT_3D, STAGE_CUBE_MAP, STAGE_PASS_THROUGH,
    STAGE_CLIP_PLANE
};

/* Bits 12 and up of an output word. */
enum {
    OUT_DOT_CD = 1, OUT_DOT_AB = 2, OUT_MUX = 4, OUT_SCALE = 0x38,
    OUT_CD_TO_ALPHA = 0x40, OUT_AB_TO_ALPHA = 0x80
};

static const char *const registers[16] = {
    "zero", "c0", "c1", "fog", "v0", "v1", "zero", "zero",
    "t0", "t1", "t2", "t3", "r0", "r1", "sum", "product"
};

static uint32_t stage_mode(uint32_t stage_program, int stage)
{
    return stage_program >> 5 * stage & 0x1F;
}

int pixel_stage_samples(uint32_t stage_program, int stage)
{
    uint32_t mode = stage_mode(stage_program, stage);

    return mode == STAGE_PROJECT_2D || mode == STAGE_PROJECT_3D || mode == STAGE_CUBE_MAP;
}

void pixel_state_read(PixelState *state, const uint32_t *reg)
{
    uint32_t stages = REG(SET_COMBINER_CONTROL) & 0xFF;

    memset(state, 0, sizeof *state);
    state->control = REG(SET_COMBINER_CONTROL);
    for (uint32_t i = 0; i < stages && i < 8; i++) {
        state->color_icw[i] = REG(SET_COMBINER_COLOR_ICW + 4 * i);
        state->alpha_icw[i] = REG(SET_COMBINER_ALPHA_ICW + 4 * i);
        state->color_ocw[i] = REG(SET_COMBINER_COLOR_OCW + 4 * i);
        state->alpha_ocw[i] = REG(SET_COMBINER_ALPHA_OCW + 4 * i);
    }
    state->final0 = REG(SET_COMBINER_SPECULAR_FOG_CW0);
    state->final1 = REG(SET_COMBINER_SPECULAR_FOG_CW1);
    state->stage_program = REG(SET_SHADER_STAGE_PROGRAM);
    for (int i = 0; i < 4; i++)
        if (stage_mode(state->stage_program, i) == STAGE_CLIP_PLANE)
            state->clip_planes = REG(SET_SHADER_CLIP_PLANE_MODE);
    if (REG(SET_ALPHA_TEST_ENABLE))
        state->alpha_func = REG(SET_ALPHA_FUNC);
    state->flat = REG(SET_SHADE_MODE) == 0x1D00;
}

/* Whether one of the four bytes is the alpha of this register. */
static bool takes_alpha(uint32_t inputs, uint32_t name)
{
    for (; inputs; inputs >>= 8)
        if ((inputs & 0x1F) == (0x10 | name))
            return true;
    return false;
}

bool pixel_state_reads_alpha(const PixelState *state, int stage)
{
    const uint32_t name = 8 + (uint32_t)stage;

    /* The first one's is what r0 begins with. */
    if (!stage || takes_alpha(state->final0, name) || takes_alpha(state->final1 & 0xFFFFFF00, name))
        return true;
    for (int i = 0; i < 8; i++)
        if (takes_alpha(state->color_icw[i], name) || takes_alpha(state->alpha_icw[i], name))
            return true;
    return false;
}

/* One input byte as GLSL: a vec3 for the colours, a float for alpha. */
static void input_text(char out[80], uint32_t byte, int alpha)
{
    static const char *const mappings[8] = {
        "max(%s, 0.0)", "(1.0 - clamp(%s, 0.0, 1.0))", "(2.0 * max(%s, 0.0) - 1.0)",
        "(1.0 - 2.0 * max(%s, 0.0))", "(max(%s, 0.0) - 0.5)", "(0.5 - max(%s, 0.0))",
        "%s", "(-%s)"
    };
    const char *name = registers[byte & 0xF];
    char value[32];

    if (alpha)
        snprintf(value, sizeof value, "%s.%c", name, byte & 0x10 ? 'a' : 'b');
    else
        snprintf(value, sizeof value, byte & 0x10 ? "vec3(%s.a)" : "%s.rgb", name);
    snprintf(out, 80, mappings[byte >> 5 & 7], value);
}

/* Four inputs from the bytes of a word, highest first: a, b, c and d. */
static void write_inputs(Text *out, uint32_t word, int alpha)
{
    char text[80];

    for (int i = 0; i < 4; i++) {
        input_text(text, word >> (24 - 8 * i) & 0xFF, alpha);
        text_add(out, alpha ? "        float a%c = %s;\n" : "        vec3 %c = %s;\n",
                 "abcd"[i], text);
    }
}

static const char *scale_format(uint32_t flags)
{
    switch (flags & OUT_SCALE) {
    case 0x08: return "(%s - 0.5)";
    case 0x10: return "%s * 2.0";
    case 0x18: return "(%s - 0.5) * 2.0";
    case 0x20: return "%s * 4.0";
    case 0x30: return "%s * 0.5";
    default:   return "%s";
    }
}

static void write_result(Text *out, const char *type, const char *name, uint32_t flags,
                         const char *value)
{
    char scaled[80];

    snprintf(scaled, sizeof scaled, scale_format(flags), value);
    text_add(out, "        %s %s = clamp(%s, -1.0, 1.0);\n", type, name, scaled);
}

static void write_stage(Text *out, const PixelState *state, uint32_t stage)
{
    uint32_t control = state->control >> 8;
    uint32_t color = state->color_ocw[stage], alpha = state->alpha_ocw[stage];
    uint32_t color_flags = color >> 12, alpha_flags = alpha >> 12;

    text_add(out, "    {\n        c0 = factor0[%u];\n        c1 = factor1[%u];\n",
             control & 0x010 ? stage : 0, control & 0x100 ? stage : 0);
    text_add(out, control & 1 ? "        bool second = r0.a >= 0.5;\n"
                              : "        bool second = (int(r0.a * 255.0) & 1) != 0;\n");
    write_inputs(out, state->color_icw[stage], 0);
    write_inputs(out, state->alpha_icw[stage], 1);
    text_add(out, color_flags & OUT_DOT_AB ? "        vec3 first = vec3(dot(a, b));\n"
                                           : "        vec3 first = a * b;\n");
    text_add(out, color_flags & OUT_DOT_CD ? "        vec3 last = vec3(dot(c, d));\n"
                                           : "        vec3 last = c * d;\n");
    text_add(out, "        float alpha_first = aa * ab, alpha_last = ac * ad;\n");
    write_result(out, "vec3", "out_ab", color_flags, "first");
    write_result(out, "vec3", "out_cd", color_flags, "last");
    write_result(out, "vec3", "out_sum", color_flags,
                 color_flags & OUT_MUX ? "(second ? last : first)" : "(first + last)");
    write_result(out, "float", "alpha_ab", alpha_flags, "alpha_first");
    write_result(out, "float", "alpha_cd", alpha_flags, "alpha_last");
    write_result(out, "float", "alpha_sum", alpha_flags,
                 alpha_flags & OUT_MUX ? "(second ? alpha_last : alpha_first)"
                                       : "(alpha_first + alpha_last)");

    if (color >> 4 & 0xF)
        text_add(out, color_flags & OUT_AB_TO_ALPHA ? "        %s = vec4(out_ab, out_ab.b);\n"
                                                    : "        %s.rgb = out_ab;\n",
                 registers[color >> 4 & 0xF]);
    if (color & 0xF)
        text_add(out, color_flags & OUT_CD_TO_ALPHA ? "        %s = vec4(out_cd, out_cd.b);\n"
                                                    : "        %s.rgb = out_cd;\n",
                 registers[color & 0xF]);
    if (color >> 8 & 0xF)
        text_add(out, "        %s.rgb = out_sum;\n", registers[color >> 8 & 0xF]);
    if (alpha >> 4 & 0xF)
        text_add(out, "        %s.a = alpha_ab;\n", registers[alpha >> 4 & 0xF]);
    if (alpha & 0xF)
        text_add(out, "        %s.a = alpha_cd;\n", registers[alpha & 0xF]);
    if (alpha >> 8 & 0xF)
        text_add(out, "        %s.a = alpha_sum;\n", registers[alpha >> 8 & 0xF]);
    text_add(out, "        zero = vec4(0.0);\n    }\n");
}

bool pixel_state_with_fog(PixelState *state)
{
    /* The last combiner: the colour as it is, and mixed with that of the fog. The rest is the same. */
    enum { PLAIN = 0x0000000C, FOGGED = 0x130C0300, REST = 0x00001C80 };

    if (state->final0 != PLAIN || state->final1 != REST)
        return false;
    state->final0 = FOGGED;
    return true;
}

static void write_final(Text *out, const PixelState *state)
{
    uint32_t flags = state->final1 & 0xFF;
    char text[80];

    if (!state->final0 && !state->final1) {
        text_add(out, "    result = r0;\n");
        return;
    }
    text_add(out, "    c0 = final0;\n    c1 = final1;\n");
    text_add(out, "    sum = vec4(%s + %s, 0.0);\n", flags & 0x40 ? "(1.0 - v1.rgb)" : "v1.rgb",
             flags & 0x20 ? "(1.0 - r0.rgb)" : "r0.rgb");
    if (flags & 0x80)
        text_add(out, "    sum = clamp(sum, 0.0, 1.0);\n");
    input_text(text, state->final1 >> 24, 0);
    text_add(out, "    vec3 e = %s;\n", text);
    input_text(text, state->final1 >> 16 & 0xFF, 0);
    text_add(out, "    vec3 f = %s;\n    product = vec4(e * f, 0.0);\n", text);
    for (int i = 0; i < 4; i++) {
        input_text(text, state->final0 >> (24 - 8 * i) & 0xFF, 0);
        text_add(out, "    vec3 %c = %s;\n", "abcd"[i], text);
    }
    input_text(text, state->final1 >> 8 & 0xFF, 1);
    text_add(out, "    result = vec4(d + mix(c, b, a), %s);\n", text);
}

static void write_texture(Text *out, const PixelState *state, int i)
{
    uint32_t mode = stage_mode(state->stage_program, i);

    switch (mode) {
    case STAGE_NONE:
        text_add(out, "    vec4 t%d = vec4(0.0, 0.0, 0.0, 1.0);\n", i);
        break;
    case STAGE_PROJECT_2D:
    case STAGE_PROJECT_3D:
    case STAGE_CUBE_MAP:
        if (state->texture[i].kind == TEXTURE_CUBE) {
            text_add(out, "    vec4 t%d = texture(texture%d, coord%d.xyz);\n", i, i, i);
        } else if (state->texture[i].kind == TEXTURE_VOLUME) {
            text_add(out, "    vec3 uv%d = coord%d.xyz / (coord%d.w != 0.0 ? coord%d.w : 1.0);\n", i, i, i, i);
            text_add(out, "    vec4 t%d = texture(texture%d, uv%d);\n", i, i, i);
        } else {
            text_add(out, "    vec2 uv%d = coord%d.xy / (coord%d.w != 0.0 ? coord%d.w : 1.0)"
                          " * texture_scale[%d].xy;\n", i, i, i, i, i);
            if (state->texture[i].border & SMOOTHED)
                text_add(out, "    vec4 t%d = smoothed(texture%d, uv%d, color0.rgb == vec3(0.0));\n", i, i, i);
            else
                text_add(out, "    vec4 t%d = texture(texture%d, uv%d);\n", i, i, i);
        }
        if (state->texture[i].opaque)
            text_add(out, "    t%d.a = 1.0;\n", i);
        for (int axis = 0; axis < (state->texture[i].kind == TEXTURE_VOLUME ? 3 : 2); axis++)
            if (state->texture[i].border & 1 << axis)
                text_add(out, "    if (uv%d.%c < 0.0 || uv%d.%c > 1.0) t%d = border_color[%d];\n",
                         i, "xyz"[axis], i, "xyz"[axis], i, i);
        if (state->texture[i].alpha_kill)
            text_add(out, "    if (t%d.a == 0.0) discard;\n", i);
        break;
    case STAGE_PASS_THROUGH:
        text_add(out, "    vec4 t%d = clamp(coord%d, 0.0, 1.0);\n", i, i);
        break;
    case STAGE_CLIP_PLANE:
        text_add(out, "    vec4 t%d = vec4(0.0);\n", i);
        for (int j = 0; j < 4; j++)
            text_add(out, "    if (coord%d.%c %s 0.0) discard;\n", i, "xyzw"[j],
                     state->clip_planes >> (4 * i + j) & 1 ? ">=" : "<");
        break;
    default:
        fprintf(stderr, "[GPU] texture stage %d uses mode 0x%02X, not supported\n", i, mode);
        text_add(out, "    vec4 t%d = vec4(0.0);\n", i);
        break;
    }
}

/* For small pictures and letters. A wide filter takes the steps out of their edges and a steep curve makes the edges firm
 * again, but only where something ends: what fades softly goes on doing so. Black ones are the dark edge of something and lie
 * on top of each other, so firm ones would add up to steps. The faintest of them is the letter beside it in the picture. */
static void write_smoothed(Text *out)
{
    text_add(out, "vec4 smoothed(sampler2D picture, vec2 at, bool dark) {\n"
                  "    vec2 size = vec2(textureSize(picture, 0)), place = at * size - 0.5, f = fract(place), g = 1.0 - f;\n"
                  "    vec2 wide[4] = vec2[4](g * g * g / 6.0, (4.0 - 6.0 * f * f + 3.0 * f * f * f) / 6.0,\n"
                  "                           (4.0 - 6.0 * g * g + 3.0 * g * g * g) / 6.0, f * f * f / 6.0);\n"
                  "    vec2 firm[4] = vec2[4](-0.5 * f * g * g, 1.0 + f * f * (1.5 * f - 2.5),\n"
                  "                           1.0 + g * g * (1.5 * g - 2.5), -0.5 * g * f * f);\n"
                  "    vec4 color = vec4(0.0);\n"
                  "    float alpha = 0.0, low = 1.0, high = 0.0;\n"
                  "    for (int y = 0; y < 4; y++)\n"
                  "        for (int x = 0; x < 4; x++) {\n"
                  "            vec4 texel = textureLod(picture, (floor(place) + vec2(x, y) - 0.5) / size, 0.0);\n"
                  "            color += vec4(texel.rgb * texel.a, texel.a)\n"
                  "                     * mix(wide[x].x, firm[x].x, 0.7) * mix(wide[y].y, firm[y].y, 0.7);\n"
                  "            alpha += texel.a * wide[x].x * wide[y].y;\n"
                  "            low = min(low, texel.a);\n"
                  "            high = max(high, texel.a);\n"
                  "        }\n"
                  "    float range = high - low, steep = mix(1.0, 4.0, smoothstep(0.3, 0.8, range));\n"
                  "    if (range > 0.004)\n"
                  "        alpha = low + range * (dark ? clamp((alpha - low) / range * 1.3 - 0.3, 0.0, 1.0)\n"
                  "                               : clamp(((alpha - low) / range - 0.5) * steep + 0.5, 0.0, 1.0));\n"
                  "    return vec4(clamp(color.rgb / max(color.a, 0.004), 0.0, 1.0), alpha);\n"
                  "}\n");
}

void pixel_shader_write_figures(Text *out)
{
    text_add(out, "layout(std140, set = 3, binding = 1) uniform Sun {\n"
                  "    vec4 sun_across, sun_down, sun_toward, sun_direction, sun_light, sun_shade, sun_size;\n"
                  "    vec4 figure_across, figure_down, figure_away, figure_whole, figure_area[8], figures;\n"
                  "};\n");
    /* The share of 4 by 4 texels, for whatever is farther from the sun than a figure. */
    text_add(out, "float figure_covers() {\n"
                  "    vec4 at = vec4(sun_at, 1.0);\n"
                  "    vec2 on = vec2(dot(figure_across, at), dot(figure_down, at)), edge = abs(on - 0.5);\n"
                  "    if (any(lessThan(on, figure_whole.xy)) || any(greaterThan(on, figure_whole.zw)))\n"
                  "        return 0.0;\n"
                  "    int area = 0;\n"
                  "    while (area < int(figures.x) && (any(lessThan(on, figure_area[area].xy)) || any(greaterThan(on, figure_area[area].zw))))\n"
                  "        area++;\n"
                  "    if (area >= int(figures.x))\n"
                  "        return 0.0;\n"
                  "    vec2 place = on * figures.y - 0.5, corner = floor(place), f = place - corner;\n"
                  "    float away = min(dot(figure_away, at), 0.98) - figures.z, sum = 0.0, all = 0.0;\n"
                  "    for (int y = -1; y <= 1; y += 2)\n"
                  "        for (int x = -1; x <= 1; x += 2) {\n"
                  "            vec2 move = vec2(x, y);\n"
                  "            vec4 found = textureGather(sun_figures, (corner + move + 1.0) / figures.y);\n"
                  "            vec4 u = move.x - f.x + vec4(0.0, 1.0, 1.0, 0.0), v = move.y - f.y + vec4(1.0, 1.0, 0.0, 0.0);\n"
                  "            vec4 weight = max(1.0 - u * u / 4.0, 0.0) * max(1.0 - v * v / 4.0, 0.0);\n"
                  "            sum += dot(weight, clamp((away - found) * figures.w, 0.0, 1.0));\n"
                  "            all += dot(weight, vec4(1.0));\n"
                  "        }\n"
                  "    return sum / all * (1.0 - smoothstep(0.42, 0.49, max(edge.x, edge.y)));\n"
                  "}\n");
}

/* How much of the sun reaches a place: the share of 6 by 6 texels of the map that nothing nearer to the sun covers, those in the
 * middle counting most, so that an edge fades evenly wherever it lies between them. The map knows where there is none or nothing
 * throws a shadow, and one look is enough. Where the middle and the corners agree, five are.
 * Each is compared with the plane of the surface below it, or a slope would shade itself in stripes; tufts have the normal of the
 * ground and take that. A flat piece of something round that is turned away already would shade itself with a hard edge, while
 * the light still fades: what is that near does not count there. */
static void write_sun(Text *out)
{
    text_add(out, "vec4 sun_lights(vec4 found, vec2 move, vec2 f, vec2 rise, float height, inout float sum, inout float all) {\n"
                  "    vec4 u = move.x - f.x + vec4(0.0, 1.0, 1.0, 0.0), v = move.y - f.y + vec4(1.0, 1.0, 0.0, 0.0);\n"
                  "    vec4 weight = max(1.0 - u * u / 9.0, 0.0) * max(1.0 - v * v / 9.0, 0.0);\n"
                  "    vec4 lit = clamp(1.0 - (found - (height + u * rise.x + v * rise.y)) * sun_size.z / sun_size.w, 0.0, 1.0);\n"
                  "    weight *= weight;\n"
                  "    sum += dot(weight, lit);\n"
                  "    all += dot(weight, vec4(1.0));\n"
                  "    return lit;\n"
                  "}\n"
                  "float sun_reaches(vec3 plane) {\n"
                  "    vec3 normal = normalize(sun_corner.xyz);\n"
                  "    float facing = dot(normal, sun_direction.xyz);\n"
                  "    plane *= (dot(plane, normal) < 0.0 ? -1.0 : 1.0) / max(length(plane), 1e-9);\n"
                  "    float turned = facing - dot(plane, sun_direction.xyz);\n"
                  "    if (dot(plane, normal) < 0.5 || facing - turned < 0.15)\n"
                  "        plane = normal;\n"
                  "    if (facing <= 0.0)\n"
                  "        return 0.0;\n"
                  "    vec3 slope = vec3(dot(plane, sun_across.xyz), dot(plane, sun_down.xyz), dot(plane, sun_toward.xyz));\n"
                  "    float texel = sun_size.w / sun_size.z;\n"
                  "    vec2 rise = vec2(slope.x, slope.y) * sun_size.w * sun_size.w / (slope.z * sun_size.z * sun_size.z);\n"
                  "    rise = -clamp(rise, vec2(-4.0 * texel), vec2(4.0 * texel));\n"
                  "    vec4 at = vec4(sun_at, 1.0);\n"
                  "    vec2 place = vec2(dot(sun_across, at), dot(sun_down, at)) - 0.5, corner = floor(place), f = place - corner;\n"
                  "    float height = dot(sun_toward, at) + 1.5 * texel + clamp(turned * 3.0, 0.0, 1.2) / sun_size.z, sum = 0.0, all = 0.0;\n"
                  "    vec4 found = textureGather(sun_map, (corner + 1.0) * sun_size.xy);\n"
                  "    vec4 bits = mod(floor(found * 65535.0 + 0.5), 4.0), even = mod(bits, 2.0);\n"
                  "    vec4 lit = sun_lights(found, vec2(0.0), f, rise, height, sum, all);\n"
                  "    if (dot(even, vec4(1.0)) > 3.5)\n"
                  "        return dot(lit, vec4(0.25)) * smoothstep(0.0, 0.6, facing);\n"
                  "    float least = min(min(lit.x, lit.y), min(lit.z, lit.w));\n"
                  "    if (least > 0.99 && dot(min(bits, 1.0), vec4(1.0)) > 3.5)\n"
                  "        return smoothstep(0.0, 0.6, facing);\n"
                  "    float most = max(max(lit.x, lit.y), max(lit.z, lit.w));\n"
                  "    const vec2 around[8] = vec2[8](vec2(-2.0), vec2(2.0, -2.0), vec2(-2.0, 2.0), vec2(2.0), vec2(-2.0, 0.0), vec2(2.0, 0.0),\n"
                  "                                   vec2(0.0, -2.0), vec2(0.0, 2.0));\n"
                  "    for (int i = 0; i < 8; i++) {\n"
                  "        if (i == 4 && most - least < 0.01)\n"
                  "            return least * smoothstep(0.0, 0.6, facing);\n"
                  "        lit = sun_lights(textureGather(sun_map, (corner + around[i] + 1.0) * sun_size.xy), around[i], f, rise, height, sum, all);\n"
                  "        least = min(least, min(min(lit.x, lit.y), min(lit.z, lit.w)));\n"
                  "        most = max(most, max(max(lit.x, lit.y), max(lit.z, lit.w)));\n"
                  "    }\n"
                  "    return sum / all * smoothstep(0.0, 0.6, facing);\n"
                  "}\n");
}

/* The colour the land is painted in, lit or shaded. What is painted dark is mostly a shadow already and gets no second one, what
 * sees no sky stays as it is, and what is warm stays warm: a cool shade over orange is grey. White sand and snow are as bright as
 * they can be without the sun, and lava has its own light. */
static void write_sunlit(Text *out, const PixelState *state)
{
    /* Below a roof nothing changes, and the looks at the maps are saved. */
    text_add(out, "    vec3 plane = cross(dFdx(sun_at), dFdy(sun_at));\n"
                  "    float covers = 0.0, reaches = 0.0, open = smoothstep(0.05, 0.25, sun_corner.w);\n"
                  "    if (open > 0.0) {\n"
                  "        covers = figure_covers();\n"
                  "        reaches = sun_reaches(plane) * (1.0 - covers);\n"
                  "    }\n"
                  "    float painted = dot(v0.rgb, vec3(0.3, 0.59, 0.11)) * 255.0 / 128.0;\n"
                  "    vec3 bare = t0.rgb * v0.rgb;\n"
                  "    float warm = clamp((bare.r - bare.b) / max(bare.r, 0.01), 0.0, 1.0) * step(bare.g, bare.r);\n"
                  "    vec3 shaded = mix(sun_shade.rgb, vec3(1.12, 0.94, 0.80) * dot(sun_shade.rgb, vec3(0.3, 0.59, 0.11)), warm);\n"
                  "    shaded = mix(vec3(1.0), shaded, smoothstep(sun_light.w, sun_shade.w, painted)) * (1.0 - 0.3 * covers);\n"
                  "    vec3 light = mix(sun_light.rgb, vec3(1.0), smoothstep(0.9, 1.25, max(bare.r, max(bare.g, bare.b)) * 2.0));\n"
                  "    float glows = smoothstep(0.25, 0.38, bare.r) * (1.0 - smoothstep(0.03, 0.08, bare.b))\n"
                  "                  * (1.0 - smoothstep(0.55, 0.75, bare.g / max(bare.r, 0.01)));\n"
                  "    v0.rgb *= mix(vec3(1.0), mix(shaded, light, reaches), open * (1.0 - glows));\n");
    /* Below the sky figures have the shadow above, elsewhere that of the game. */
    if (state->sun & SUN_FIGURES)
        text_add(out, "    t1.rgb = mix(t1.rgb, vec3(1.0), open);\n");
}

/* As the game's own programs do it at the corners, but these lie too far apart. At a hard edge their normals are turned halfway to the
 * other side, which would leave a dark rim: there the surface itself says where it looks. Close to its source the light is whiter. */
static void write_lamps(Text *out, int binding)
{
    text_add(out, "layout(std140, set = 3, binding = %d) uniform Lamps {\n"
                  "    vec4 lamp_at[%d], lamp_color[%d], lamp_count, ground, ground_size;\n"
                  "};\n"
                  "vec3 lamps_shine(vec3 plane) {\n"
                  "    vec3 sum = vec3(0.0), normal = normalize(sun_corner.xyz);\n"
                  "    plane /= max(length(plane), 1e-9);\n"
                  "    normal = normalize(mix(plane, normal, smoothstep(0.55, 0.85, dot(plane, normal))));\n"
                  "    for (int i = 0; i < int(lamp_count.x); i++) {\n"
                  "        vec3 to = lamp_at[i].xyz - sun_at, color = lamp_color[i].rgb;\n"
                  "        float square = dot(to, to), fades = 1.0 - square * lamp_at[i].w;\n"
                  "        if (fades <= 0.0)\n"
                  "            continue;\n"
                  "        fades *= fades / (1.0 + square * lamp_color[i].w);\n"
                  "        color += (max(color.r, max(color.g, color.b)) - color) * (0.12 + 0.3 * fades * fades);\n"
                  "        sum += color * fades * (0.6 + 0.4 * dot(normal, to) / (sqrt(square) + 0.5));\n"
                  "    }\n"
                  "    return sum;\n"
                  "}\n", binding, LAMPS, LAMPS);
}

/* How open the ground is at a place, from the four texels around it. Each has several floors, of which the one at this height counts.
 * Where there is none, as on walls, it is what the corners say. The lowest bit of a height says that there is one floor only, which goes
 * on evenly: then one look at all four is enough. */
static void write_ground(Text *out)
{
    text_add(out, "layout(location = 9) in vec4 painted_anew;\nlayout(location = 10) in vec3 lava;\n"
                  "float openness() {\n"
                  "    float up = smoothstep(0.35, 0.7, normalize(sun_corner.xyz).y) * ground.w, sum = 0.0, all = 0.0;\n"
                  "    if (up <= 0.0)\n"
                  "        return painted_anew.a;\n"
                  "    vec2 place = (sun_at.xz - ground.xy) * ground.z - 0.5, corner = floor(place), f = place - corner;\n"
                  "    vec4 first = texelFetch(ground_heights, clamp(ivec2(corner), ivec2(0), ivec2(ground_size.zw) - 1), 0);\n"
                  "    if (mod(floor(first.x * 65535.0 + 0.5), 2.0) > 0.5 && abs(ground_size.x + first.x * ground_size.y - sun_at.y) < 1.2) {\n"
                  "        vec4 open = textureGather(ground_open, (corner + 1.0) / ground_size.zw) * (255.0 / 128.0);\n"
                  "        float here = mix(mix(open.w, open.z, f.x), mix(open.x, open.y, f.x), f.y);\n"
                  "        return mix(painted_anew.a, mix(1.0, here, ground.w), min(up / ground.w, 1.0));\n"
                  "    }\n"
                  "    for (int i = 0; i < 4; i++) {\n"
                  "        ivec2 move = ivec2(i & 1, i >> 1), texel = clamp(ivec2(corner) + move, ivec2(0), ivec2(ground_size.zw) - 1);\n"
                  "        vec4 height = texelFetch(ground_heights, texel, 0), open = texelFetch(ground_open, texel, 0) * (255.0 / 128.0);\n"
                  "        vec4 off = abs(ground_size.x + height * ground_size.y - sun_at.y) + vec4(equal(height, vec4(0.0))) * 1e6;\n"
                  "        float least = min(min(off.x, off.y), min(off.z, off.w));\n"
                  "        vec4 is = vec4(lessThanEqual(off, vec4(least)));\n"
                  "        float weight = (move.x == 1 ? f.x : 1.0 - f.x) * (move.y == 1 ? f.y : 1.0 - f.y) * (1.0 - smoothstep(1.0, 2.0, least));\n"
                  "        float here = dot(is, open) / dot(is, vec4(1.0));\n"
                  "        weight *= step(0.004, here);\n"
                  "        sum += weight * here;\n"
                  "        all += weight;\n"
                  "    }\n"
                  "    return mix(painted_anew.a, mix(1.0, sum / max(all, 1e-4), ground.w), step(0.0001, all) * min(all * 4.0, 1.0) * min(up / ground.w, 1.0));\n"
                  "}\n");
}

/* What would be brighter than the picture can show comes near to that limit and keeps its colour. */
static void write_lamplit(Text *out)
{
    text_add(out, "    if (lamp_count.x > 0.0) {\n"
                  "        vec3 shine = lamps_shine(cross(dFdx(sun_at), dFdy(sun_at))), was = t0.rgb * v0.rgb * 2.0, more = t0.rgb * shine * 2.0;\n"
                  "        float room = max(1.0 - max(was.r, max(was.g, was.b)), 0.02), most = max(more.r, max(more.g, more.b));\n"
                  "        v0.rgb += shine * (most > 0.0 ? room * (1.0 - exp(-most / room)) / most : 1.0);\n"
                  "    }\n");
}

void pixel_shader_write(Text *out, const PixelState *state)
{
    static const char *const tests[8] = {
        "false", "alpha < ref", "alpha == ref", "alpha <= ref",
        "alpha > ref", "alpha != ref", "alpha >= ref", "true"
    };
    uint32_t stages = state->control & 0xFF;
    int samplers = 0, smoothed = 0;

    if (state->sun == SUN_SEES) {
        text_add(out, "#version 450\nlayout(location = 0) out vec4 result;\nvoid main() { result = vec4(1.0 - gl_FragCoord.z); }\n");
        return;
    }
    if (state->sun == IS_WATER) {
        water_shader_write(out);
        return;
    }
    text_add(out, "#version 450\n"
                  "layout(std140, set = 3, binding = 0) uniform Draw {\n"
                  "    vec4 factor0[8], factor1[8];\n"
                  "    vec4 final0, final1;\n"
                  "    vec4 fog_color;\n"
                  "    vec4 texture_scale[4];\n"
                  "    vec4 border_color[4];\n"
                  "    vec4 alpha_ref;\n"
                  "};\n"
                  "layout(location = 0) out vec4 result;\n");
    shader_varyings(out, "in", state->every_sample ? "sample in" : "in", (int)state->flat);
    for (int i = 0; i < 4; i++)
        if (pixel_stage_samples(state->stage_program, i))
            text_add(out, "layout(set = 2, binding = %d) uniform %s texture%d;\n", samplers++,
                     state->texture[i].kind == TEXTURE_CUBE     ? "samplerCube"
                     : state->texture[i].kind == TEXTURE_VOLUME ? "sampler3D"
                                                                : "sampler2D", i);
    if (state->sun)
        text_add(out, "layout(location = 7) in vec3 sun_at;\nlayout(location = 8) in vec4 sun_corner;\n");
    if (state->sun & LAMPS_SHINE) {
        const int first = samplers + (state->sun & SUN_SHINES ? 2 : 0);

        text_add(out, "layout(set = 2, binding = %d) uniform sampler2D ground_heights;\nlayout(set = 2, binding = %d) uniform sampler2D ground_open;\n", first, first + 1);
        write_lamps(out, state->sun & SUN_SHINES ? 2 : 1);
        write_ground(out);
    }
    if (state->sun & SUN_SHINES) {
        text_add(out, "layout(set = 2, binding = %d) uniform sampler2D sun_map;\n"
                      "layout(set = 2, binding = %d) uniform sampler2D sun_figures;\n", samplers, samplers + 1);
        pixel_shader_write_figures(out);
        write_sun(out);
    }
    if (state->sun & MIRRORS)
        water_shine_write(out, samplers + (state->sun & SUN_SHINES ? 2 : 0) + (state->sun & LAMPS_SHINE ? 2 : 0));
    for (int i = 0; i < 4; i++)
        smoothed |= state->texture[i].border & SMOOTHED;
    if (smoothed)
        write_smoothed(out);
    text_add(out, "void main() {\n"
                  "    vec4 zero = vec4(0.0), c0, c1, sum, product, r1 = vec4(0.0);\n"
                  "    vec4 v0 = color0, v1 = color1, fog = vec4(fog_color.rgb, fog_amount);\n");
    for (int i = 0; i < 4; i++)
        write_texture(out, state, i);
    if (state->sun & LAMPS_SHINE)
        text_add(out, "    v0.rgb = min(v0.rgb * painted_anew.rgb * openness() + lava, 1.0);\n");
    if (state->sun & LIGHT_ALONE)
        text_add(out, "    t0.rgb = vec3(0.5);\n");
    if (state->sun & SUN_SHINES)
        write_sunlit(out, state);
    if (state->sun & LAMPS_SHINE)
        write_lamplit(out);
    /* r0 starts with the first texture's alpha. */
    text_add(out, "    vec4 r0 = vec4(0.0, 0.0, 0.0, t0.a);\n");
    for (uint32_t i = 0; i < stages && i < 8; i++)
        write_stage(out, state, i);
    if (state->sun & MIRRORS)
        text_add(out, "    r0 = shines(r0, normalize(sun_corner.xyz));\n");
    write_final(out, state);
    text_add(out, "    result = clamp(result, 0.0, 1.0);\n");
    if (state->alpha_func)
        text_add(out, "    int alpha = int(result.a * 255.0 + 0.5), ref = int(alpha_ref.x);\n"
                      "    if (!(%s)) discard;\n", tests[state->alpha_func & 7]);
    text_add(out, "}\n");
}
