#ifndef HT_GPU_LOOK_SHADERS_H
#define HT_GPU_LOOK_SHADERS_H

/* What look.c draws with. Everything happens in the space of the camera: x to the right, y up, z ahead, in units of the world. */

#define LOOK_VIEW \
    "#version 450\n" \
    "layout(std140, set = 3, binding = 0) uniform View {\n" \
    "    vec4 right, up, ahead, eye;\n" \
    "    vec4 old_right, old_up, old_ahead, old_eye;\n" \
    "    vec4 lens;\n"          /* half of the picture at a distance of 1, to the side and up, now and before */ \
    "    vec4 size;\n"          /* of the small pictures and of the large one */ \
    "    vec4 fog;\n" \
    "    vec4 shade;\n"         /* the colour of the darkest corner, how strong */ \
    "    vec4 more;\n"          /* number of the frame, 1 with one before it, large pixels in a small one, what to show */ \
    "};\n" \
    "const float FAR = 1.0e5;\n" \
    "float distance_of(float depth) { return depth > 0.0 ? min(1.0 / (16777.2 * depth), FAR) : FAR; }\n" \
    /* A small pixel stands for one large one in its middle, and is where that is. */ \
    "vec2 uv_of(ivec2 at) { return (vec2(at) * more.z + floor(more.z * 0.5) + 0.5) / size.zw; }\n" \
    "vec2 small_at(vec2 uv) { return (uv * size.zw - floor(more.z * 0.5) - 0.5) / more.z; }\n" \
    "vec3 place(vec2 uv, float z) { return vec3((uv.x * 2.0 - 1.0) * lens.x * z, (1.0 - uv.y * 2.0) * lens.y * z, z); }\n" \
    "float noise(vec2 at) { return fract(52.9829189 * fract(dot(at, vec2(0.06711056, 0.00583715)))); }\n"

/* The distance of one large pixel for each small one: an average would lie where nothing is. */
static const char look_distance[] = LOOK_VIEW
    "layout(set = 2, binding = 0) uniform sampler2D depth;\n"
    "layout(location = 0) out float result;\n"
    "void main() {\n"
    "    ivec2 at = ivec2(gl_FragCoord.xy) * int(more.z) + int(more.z) / 2;\n"
    "    result = distance_of(texelFetch(depth, min(at, ivec2(size.zw) - 1), 0).r);\n"
    "}\n";

/* How much of the sky each place sees. In a few planes through the line of sight rays go along the depth to both sides. What
 * they meet covers an arc of the half circle above the place, 32 pieces of it, and is taken to be `thick`: with a horizon alone a
 * blade of grass would darken all that is behind it. */
static const char look_corners[] = LOOK_VIEW
    "layout(set = 2, binding = 0) uniform sampler2D distances;\n"
    "layout(location = 0) out float result;\n"
    "const float PI = 3.14159265;\n"
    "const int PLANES = %d, STEPS = %d;\n"
    "vec3 at_pixel(ivec2 at) {\n"
    "    at = clamp(at, ivec2(0), ivec2(size.xy) - 1);\n"
    "    return place(uv_of(at), texelFetch(distances, at, 0).r);\n"
    "}\n"
    "vec3 nearer(vec3 a, vec3 b, vec3 p) { return abs(a.z - p.z) < abs(b.z - p.z) ? a - p : p - b; }\n"
    /* From straight up to one side or the other, exact to a thousandth. */
    "float leaning(vec2 v) {\n"
    "    vec2 a = abs(v);\n"
    "    float r = min(a.x, a.y) / max(max(a.x, a.y), 1.0e-6), s = r * r;\n"
    "    float turned = ((-0.0464964749 * s + 0.15931422) * s - 0.327622764) * s * r + r;\n"
    "    if (a.x > a.y) turned = 0.5 * PI - turned;\n"
    "    if (v.y < 0.0) turned = PI - turned;\n"
    "    return v.x < 0.0 ? -turned : turned;\n"
    "}\n"
    "uint arc(float from, float to) {\n"
    "    vec2 ends = clamp(vec2(from, to) / PI + 0.5, 0.0, 1.0) * 32.0;\n"
    "    uint first = uint(ends.x + 0.5), after = uint(ends.y + 0.5);\n"
    "    return after <= first ? 0u : (0xFFFFFFFFu >> (32u - (after - first))) << first;\n"
    "}\n"
    "void main() {\n"
    "    ivec2 at = ivec2(gl_FragCoord.xy);\n"
    "    vec3 p = at_pixel(at);\n"
    "    if (p.z > 220.0) { result = 1.0; return; }\n"
    "    vec3 n = normalize(cross(nearer(at_pixel(at + ivec2(0, 1)), at_pixel(at - ivec2(0, 1)), p),\n"
    "                             nearer(at_pixel(at + ivec2(1, 0)), at_pixel(at - ivec2(1, 0)), p)));\n"
    "    vec3 v = normalize(-p);\n"
    "    if (dot(n, v) < 0.0) n = -n;\n"
    /* Far away only what is large can be seen. */
    "    float radius = 2.2 + 0.07 * p.z, thick = 0.3 * radius;\n"
    "    p += n * 0.004 * p.z;\n"
    "    float reach = clamp(radius / (p.z * lens.y) * 0.5 * size.y, 4.0, 0.22 * size.y);\n"
    "    float turn = noise(gl_FragCoord.xy + 5.588238 * mod(more.x, 64.0));\n"
    "    float start = fract(noise(gl_FragCoord.yx + 17.0) + more.x * 0.61803399);\n"
    "    float seen = 0.0, whole = 0.0;\n"
    "    for (int i = 0; i < PLANES; i++) {\n"
    "        float angle = PI * (float(i) + turn) / float(PLANES);\n"
    "        vec2 along = vec2(cos(angle), sin(angle));\n"
    "        vec3 side = vec3(along.x * lens.x / size.x, -along.y * lens.y / size.y, 0.0), axis = normalize(cross(side, v));\n"
    "        vec3 flat_n = n - axis * dot(n, axis);\n"
    "        float weight = max(length(flat_n), 0.05);\n"
    "        vec3 up_there = flat_n / weight, level = cross(up_there, axis);\n"
    "        vec2 behind = thick * vec2(dot(v, level), dot(v, up_there));\n"
    "        uint covered = 0u;\n"
    "        for (int way = -1; way <= 1; way += 2)\n"
    "            for (int k = 0; k < STEPS; k++) {\n"
    "                float far = (float(k) + start) / float(STEPS);\n"
    "                ivec2 there = at + ivec2(round(along * float(way) * (1.0 + far * far * reach)));\n"
    "                if (any(lessThan(there, ivec2(0))) || any(greaterThanEqual(there, ivec2(size.xy)))) break;\n"
    "                vec3 d = at_pixel(there) - p;\n"
    "                if (dot(d, d) > radius * radius) continue;\n"
    /* Its height over the surface, not in the plane: a whole pixel lies a little beside that, and level ground would rise. */
    /* Paths float a little above the ground, which is no step. */
    "                float height = dot(d, n);\n"
    "                height = height > 0.0 ? max(height - 0.2, 0.0) : height;\n"
    "                vec2 front = vec2(dot(d, level), height / weight), back = front - behind;\n"
    "                float from = leaning(front), turned = leaning(back) - from;\n"
    "                turned -= 2.0 * PI * round(turned / (2.0 * PI));\n"
    "                covered |= arc(min(from, from + turned), max(from, from + turned));\n"
    "            }\n"
    "        seen += weight * (1.0 - float(bitCount(covered)) / 32.0);\n"
    "        whole += weight;\n"
    "    }\n"
    "    result = whole > 0.0 ? seen / whole : 1.0;\n"
    "}\n";

/* Goes on with what earlier frames found for the same place of the world. Where the distance is another one, something else was
 * there, such as Spyro, and it begins anew. x: the light, y: the distance, z: from how many frames. */
static const char look_steady[] = LOOK_VIEW
    "layout(set = 2, binding = 0) uniform sampler2D now;\n"
    "layout(set = 2, binding = 1) uniform sampler2D distances;\n"
    "layout(set = 2, binding = 2) uniform sampler2D before;\n"
    "layout(location = 0) out vec4 result;\n"
    "void main() {\n"
    "    ivec2 at = ivec2(gl_FragCoord.xy), last = ivec2(size.xy) - 1;\n"
    "    float z = texelFetch(distances, at, 0).r, light = texelFetch(now, at, 0).r, mean = 0.0, square = 0.0;\n"
    "    vec3 p = place(uv_of(at), z);\n"
    "    vec3 world = eye.xyz + right.xyz * p.x + up.xyz * p.y + ahead.xyz * p.z - old_eye.xyz;\n"
    "    vec3 old = vec3(dot(world, old_right.xyz), dot(world, old_up.xyz), dot(world, old_ahead.xyz));\n"
    "    vec2 uv = vec2(0.5 + 0.5 * old.x / (old.z * lens.z), 0.5 - 0.5 * old.y / (old.z * lens.w));\n"
    "    vec2 spot = small_at(uv), part = fract(spot);\n"
    "    vec3 sum = vec3(0.0);\n"
    "    for (int y = -1; y <= 1; y++)\n"
    "        for (int x = -1; x <= 1; x++) {\n"
    "            float s = texelFetch(now, clamp(at + ivec2(x, y), ivec2(0), last), 0).r;\n"
    "            mean += s / 9.0;\n"
    "            square += s * s / 9.0;\n"
    "        }\n"
    "    if (more.y > 0.5 && old.z > 0.0 && all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0))))\n"
    "        for (int i = 0; i < 4; i++) {\n"
    "            ivec2 corner = ivec2(i & 1, i >> 1), there = ivec2(floor(spot)) + corner;\n"
    "            if (any(lessThan(there, ivec2(0))) || any(greaterThan(there, last))) continue;\n"
    "            vec4 was = texelFetch(before, there, 0);\n"
    "            vec2 share = mix(1.0 - part, part, vec2(corner));\n"
    "            if (abs(was.y - old.z) < 0.04 * old.z + 0.02)\n"
    "                sum += vec3(was.x, was.z, 1.0) * max(share.x * share.y, 1.0e-3);\n"
    "        }\n"
    "    float frames = 0.0;\n"
    "    if (sum.z > 0.0) {\n"
    "        float wide = 1.4 * sqrt(max(square - mean * mean, 0.0)) + 0.04;\n"
    "        float old_light = sum.x / sum.z, held = clamp(old_light, mean - wide, mean + wide);\n"
    /* Where somebody has just gone away, the past is of no use. */
    "        frames = min(sum.y / sum.z, mix(15.0, 2.0, smoothstep(0.01, 0.10, abs(held - old_light))));\n"
    "        light = mix(held, light, 1.0 / (frames + 1.0));\n"
    "    }\n"
    "    result = vec4(light, z, frames + 1.0, 1.0);\n"
    "}\n";

/* Takes out the noise that is left, only among neighbours on the same surface. */
static const char look_calm[] = LOOK_VIEW
    "layout(set = 2, binding = 0) uniform sampler2D light;\n"
    "layout(location = 0) out vec4 result;\n"
    "void main() {\n"
    "    ivec2 at = ivec2(gl_FragCoord.xy), last = ivec2(size.xy) - 1;\n"
    "    vec4 here = texelFetch(light, at, 0);\n"
    "    float l = texelFetch(light, max(at - ivec2(1, 0), ivec2(0)), 0).y - here.y, r = texelFetch(light, min(at + ivec2(1, 0), last), 0).y - here.y;\n"
    "    float u = texelFetch(light, max(at - ivec2(0, 1), ivec2(0)), 0).y - here.y, d = texelFetch(light, min(at + ivec2(0, 1), last), 0).y - here.y;\n"
    "    vec2 slope = vec2(abs(l) < abs(r) ? -l : r, abs(u) < abs(d) ? -u : d), sum = vec2(here.x, 1.0);\n"
    "    int far = here.z < 4.0 ? 2 : 1;\n"
    "    for (int y = -2; y <= 2; y++)\n"
    "        for (int x = abs(y) - 2; x <= 2 - abs(y); x++) {\n"
    "            if (x == 0 && y == 0) continue;\n"
    "            vec4 s = texelFetch(light, clamp(at + ivec2(x, y) * far, ivec2(0), last), 0);\n"
    "            float off = abs(s.y - here.y - dot(slope, vec2(x, y) * float(far)));\n"
    "            float weight = exp(-float(x * x + y * y) / 5.0) * max(0.0, 1.0 - off / (0.012 * here.y + 0.02));\n"
    "            sum += vec2(s.x, 1.0) * weight;\n"
    "        }\n"
    "    result = vec4(sum.x / sum.y, here.y, 0.0, 1.0);\n"
    "}\n";

/* What the picture is multiplied by, half of it: one that is brighter than before has to fit too. */
static const char look_shade[] = LOOK_VIEW
    "layout(set = 2, binding = 0) uniform sampler2D light;\n"
    "layout(set = 2, binding = 1) uniform sampler2D depth;\n"
    "layout(set = 2, binding = 2) uniform sampler2D kinds;\n"
    "layout(location = 0) out vec4 result;\n"
    "void main() {\n"
    "    float d = texelFetch(depth, ivec2(gl_FragCoord.xy), 0).r, z = distance_of(d), best = 1.0e9, nearest = 1.0;\n"
    "    vec2 spot = small_at(gl_FragCoord.xy / size.zw), part = fract(spot), sum = vec2(0.0);\n"
    "    for (int i = 0; i < 4; i++) {\n"
    "        ivec2 corner = ivec2(i & 1, i >> 1);\n"
    "        vec2 s = texelFetch(light, clamp(ivec2(floor(spot)) + corner, ivec2(0), ivec2(size.xy) - 1), 0).xy;\n"
    "        vec2 share = mix(1.0 - part, part, vec2(corner));\n"
    "        float off = abs(s.y - z);\n"
    "        sum += vec2(s.x, 1.0) * share.x * share.y * max(0.0, 1.0 - off / (0.03 * z + 0.05));\n"
    "        if (off < best) { best = off; nearest = s.x; }\n"
    "    }\n"
    "    float open = sum.y > 0.02 ? sum.x / sum.y : nearest;\n"
    "    float clear = clamp(clamp(fog.x * d + fog.y, 0.0, 1.0) * fog.z + fog.w, 0.0, 1.0);\n"
    "    float strength = shade.a * clear * (1.0 - smoothstep(120.0, 200.0, z));\n"
    "    vec2 there = texelFetch(kinds, ivec2(gl_FragCoord.xy), 0).rg;\n"
    "    int kind = int(there.r * 255.0 + 0.5);\n"
    /* Where a shadow is painted already, a second one would make a hole of it. */
    "    strength *= mix(0.2, 1.0, smoothstep(0.08, 0.40, there.g));\n"
    /* Figures have a light of their own, and gems have to sparkle: they and other small things stay as they are. */
    "    if (kind == 1 || kind == 2) strength = 0.0;\n"
    "    vec3 dark = mix(vec3(1.0), mix(shade.rgb, vec3(1.0), pow(clamp(open, 0.0, 1.0), 2.4)), strength);\n"
    "    result = vec4(more.w > 0.5 ? vec3(open) : dark * 0.5, 1.0);\n"
    "}\n";

#endif
