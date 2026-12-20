cbuffer ChamsParameters : register(b1) {
    float4 native_parameters[CHAMS_BUFFER_SIZE];
};

// The build tool splices this after the original pixel shader. original_color is
// its result, not a vertex attribute; world_position comes from the game's VS.
struct Pixel {
    float4 color : SV_Target0;
    float depth : SV_Depth;
};

Pixel main(float4 original_color : COLOR0, float3 world_position : TEXCOORD3, float4 position : SV_Position) {
    float4 control = native_parameters[CHAMS_OVERLAY_INDEX];
    uint mask_flags = (uint)floor(control.x / 2.0);
    control.x -= floor(control.x / 2.0) * 2.0;
    bool mask_only = (mask_flags & 4) != 0;
    float4 result = original_color;
    float packed = -control.w;
    bool preview = packed >= 65536.0;
    packed -= preview ? 65536.0 : 0.0;
    bool depth_only = packed >= 32768.0;
    packed -= depth_only ? 32768.0 : 0.0;
    bool hurt = packed >= 16384.0;
    packed -= hurt ? 16384.0 : 0.0;
    [branch] if (control.w < -1023.5 && !depth_only && !mask_only) {
        float time = (floor(packed) - (packed >= 8192.0 ? 8192.0 : 1024.0)) / 60.0;
        float opacity = saturate(frac(packed) / 0.99);
        float3 normal = normalize(cross(ddx(world_position), ddy(world_position)) + 0.000001);
        float3 view = preview ? float3(0.0, 0.0, -1.0) : normalize(-world_position + 0.000001);
        // Inventory model coordinates use a different scale from world draws.
        // Pixel-space ribbons stay broad and stable on the small UI mannequin.
        float3 pattern_position = preview ? float3(position.xy * 0.012, 0.0) : world_position;
        float3 light = normalize(float3(-0.35, 0.8, -0.55));
        float facing = abs(dot(normal, view));
        float diffuse = 0.8 + 0.2 * abs(dot(normal, light));
        float rim = pow(saturate(1.0 - facing), 3.0);

        float specular = saturate(abs(dot(reflect(-light, normal), view)));
        float3 skin = original_color.rgb;
        if (hurt) {
            skin = lerp(skin, float3(0.8, 0.0, 0.0), 0.5);
        }
        uint material = (mask_flags >> 4) & 7;
        [branch] if (material == 1) {
            float3 contour_position = pattern_position;
            contour_position.y = preview ? -contour_position.y : contour_position.y;
            float field = contour_position.y * 31.0 + contour_position.x * 4.0
                + sin(contour_position.z * 5.2 + contour_position.y * 3.0) * 0.85 - time * 3.3;
            float wave = 0.5 + 0.5 * sin(field);
            float contour = smoothstep(0.89, 0.99, wave);
            float halo = smoothstep(0.65, 0.96, wave);
            float3 accent = control.rgb * (contour * 0.62 + halo * 0.10) * opacity;
            // Screen-blend the lines so the native skin keeps its brightness between them.
            result.rgb = skin + (1.0 - saturate(skin)) * accent;
        } else if (material == 2) {
            // screen space on purpose: the model reads as a cutout into space
            float2 uv = position.xy / 900.0;
            float cloud = 0.0;
            float amplitude = 0.5;
            float frequency = 3.0;
            [unroll] for (int octave = 0; octave < 4; ++octave) {
                cloud += amplitude * (0.5 + 0.5 * sin(uv.x * frequency * 6.1 + sin(uv.y * frequency * 4.3 + time * 0.15) * 2.0
                    + octave * 1.7) * sin(uv.y * frequency * 5.3 - time * 0.1 + octave));
                amplitude *= 0.5;
                frequency *= 2.1;
            }
            float2 star_cell = floor(position.xy / 4.0);
            float star_seed = frac(sin(dot(star_cell, float2(127.1, 311.7))) * 43758.5453);
            float star = star_seed > 0.985 ? 0.5 + 0.5 * sin(time * 2.0 + star_seed * 600.0) : 0.0;
            float3 deep = lerp(float3(0.03, 0.02, 0.09), control.rgb * 0.8, cloud * cloud);
            float3 space = deep + float3(0.95, 0.35, 0.65) * pow(cloud, 4.0) * 0.5 + star + control.rgb * rim * 0.9;
            result.rgb = lerp(skin, saturate(space), opacity);
        } else if (material == 3) {
            // skin is already albedo times the game's own block, sky and time-of-day light, so reflecting from it keeps
            // caves dark and sunsets warm; only the sun highlight needs the angle the dll packs in
            float sun_angle = float((mask_flags >> 7) & 63) / 64.0 * 6.2831853;
            float3 sun = preview ? normalize(float3(-0.4, 0.8, -0.45)) : float3(-sin(sun_angle), cos(sun_angle), 0.0);
            float day = saturate(sun.y * 4.0 + 0.2);
            float3 sun_color = lerp(float3(1.0, 0.55, 0.25), float3(1.0, 0.96, 0.88), saturate(sun.y * 3.0));
            float3 facing_normal = dot(normal, view) < 0.0 ? -normal : normal;
            float3 drift = preview ? float3(0.0, 0.0, 0.0) : float3(sin(pattern_position.x * 2.3 + time * 0.3) * 0.2,
                (frac(pattern_position.y * 0.5) - 0.5) * 0.12, 0.0);
            float3 reflected = normalize(reflect(-view, facing_normal) + drift);
            float up = preview ? -reflected.y : reflected.y;
            // chrome reads as chrome from contrast: a hard horizon, a dark band under it and bright strips above
            float3 sky = lerp(float3(0.6, 0.7, 0.92), float3(1.05, 1.05, 1.05), saturate(up * 1.2));
            float3 ground = lerp(float3(0.22, 0.22, 0.24), float3(0.5, 0.47, 0.44), saturate(-up * 2.0));
            float3 environment = lerp(ground, sky, smoothstep(-0.015, 0.015, up));
            environment += saturate(1.0 - abs(up - 0.32) * 18.0) * 1.2 + saturate(1.0 - abs(up - 0.7) * 12.0) * 0.8;
            float luminance = dot(skin, float3(0.299, 0.587, 0.114));
            float lit = saturate(max(skin.r, max(skin.g, skin.b)) * 3.0);
            // dark skin pixels read as dim light otherwise, so only real shade (caves, night) pulls this down
            float light_level = 0.6 + 0.4 * lit;
            // silver with a hint of the accent; the skin only survives as the game's light level on it
            float3 f0 = lerp(float3(0.92, 0.93, 0.95), control.rgb, 0.18) * light_level;
            float edge = pow(1.0 - facing, 5.0);
            float sun_dot = saturate(dot(reflected, sun));
            float sun_spec = (pow(sun_dot, 400.0) * 4.0 + pow(sun_dot, 24.0) * 0.35) * day;
            float moon_spec = pow(saturate(dot(reflected, -sun)), 160.0) * (1.0 - day) * 0.5;
            float3 metal = f0 * environment + (1.0 - f0) * edge * environment * lit * 0.8;
            metal += (sun_color * sun_spec + float3(0.6, 0.7, 1.0) * moon_spec) * lit;
            result.rgb = lerp(skin, saturate(metal), opacity);
        } else if (material == 4) {
            // chams first: the skin stays, molten cracks and heat glow are screen-blended over it
            float3 lava_position = preview ? float3(position.xy * 0.012, 0.0) : pattern_position;
            lava_position.y = preview ? -lava_position.y : lava_position.y;
            float2 cells = float2(lava_position.x + lava_position.z * 0.7, lava_position.y) * 3.2;
            cells.y -= time * 0.35;
            float2 base_cell = floor(cells);
            float nearest = 10.0;
            float second = 10.0;
            [unroll] for (int dy = -1; dy <= 1; ++dy) {
                [unroll] for (int dx = -1; dx <= 1; ++dx) {
                    float2 cell = base_cell + float2(dx, dy);
                    float2 seed = frac(sin(float2(dot(cell, float2(127.1, 311.7)), dot(cell, float2(269.5, 183.3))))
                        * 43758.5453);
                    float distance = length(cells - (cell + 0.1 + seed * 0.8));
                    second = distance < nearest ? nearest : min(second, distance);
                    nearest = min(nearest, distance);
                }
            }
            float gap = second - nearest;
            float pulse = 0.7 + 0.3 * sin(time * 2.4 + cells.x * 1.7 + cells.y * 1.3);
            float core = (1.0 - smoothstep(0.0, 0.05, gap)) * pulse;
            float halo = (1.0 - smoothstep(0.0, 0.22, gap)) * pulse;
            float heat = saturate(1.4 - lava_position.y * 0.5) * 0.35 * (preview ? 0.0 : 1.0) + rim * 0.6;
            float3 warm = skin * float3(1.0, 0.86, 0.78);
            float3 glow = float3(1.0, 0.78, 0.3) * core * 1.1 + float3(1.0, 0.38, 0.06) * (halo * 0.55 + heat * 0.5);
            result.rgb = lerp(skin, warm + (1.0 - saturate(warm)) * saturate(glow), opacity);
        } else {
            float ribbon = dot(pattern_position, float3(2.7, 3.1, 1.4)) - time * 1.5;
            ribbon += sin(pattern_position.y * 3.5 + time * 0.6) * 0.8;
            ribbon += sin(pattern_position.x * 2.1 - pattern_position.z * 2.8 + time * 0.4) * 0.45;
            float wave = 0.5 + 0.5 * sin(ribbon);
            float satin = smoothstep(0.25, 0.85, wave);
            float highlight = pow(saturate(wave), 18.0);
            float strength = 0.9;
            float3 material = lerp(skin, skin * 0.8 + control.rgb * (0.18 + satin * 0.3) * diffuse, strength);
            material += lerp(control.rgb, float3(1.0, 0.9, 1.0), 0.65) * highlight * 0.5 * strength;
            material += float3(1.0, 0.9, 1.0) * pow(specular, 24.0) * 0.25 * strength;
            material += control.rgb * rim * 0.2 * strength;
            result.rgb = lerp(skin, saturate(material), opacity);
        }
    }
    Pixel output;
    output.color = result;
    // Reserve a small depth range in front of terrain while retaining model depth ordering.
    output.depth = control.w < -1023.5 && !preview && !mask_only && packed >= 8192.0 ? position.z * 0.001 : position.z;
    return output;
}
