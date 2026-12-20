Texture2D<float4> entity_mask : register(t0);
Texture2D<float4> glow_mask : register(t1);
SamplerState linear_clamp : register(s0);
cbuffer OverlayParameters : register(b0) {
    float4 color;
    float4 parameters;
    // only nebula() reads these; parameters.zw is the screen center there
    float4 ray_x;  // xyz inverse row 0, w eye x
    float4 ray_y;
    float4 ray_w;
    float4 part_center;
    float4 part_x; // xyz unit axis, w half extent
    float4 part_y;
    float4 part_z;
};
struct Vertex { float4 position:SV_Position; float2 uv:TEXCOORD0; };
Vertex vertex(uint id:SV_VertexID) {
    Vertex result;
    result.uv = float2((id << 1) & 2, id & 2);
    result.position = float4(result.uv * float2(2,-2) + float2(-1,1), 0, 1);
    return result;
}
float4 merge(Vertex input):SV_Target0 { return entity_mask.Sample(linear_clamp, input.uv); }
float downsample(float2 uv) {
    uint width,height;entity_mask.GetDimensions(width,height);
    float2 pixel=1.0/float2(width,height);
    return 0.25*(entity_mask.SampleLevel(linear_clamp,uv+pixel,0).g+entity_mask.SampleLevel(linear_clamp,uv-pixel,0).g
        +entity_mask.SampleLevel(linear_clamp,uv+float2(pixel.x,-pixel.y),0).g+entity_mask.SampleLevel(linear_clamp,uv+float2(-pixel.x,pixel.y),0).g);
}
float4 blur_horizontal(Vertex input):SV_Target0 {
    float2 step=parameters.xy;
    float value=downsample(input.uv)*0.2270270270
        +(downsample(input.uv+step*1.3846153846)+downsample(input.uv-step*1.3846153846))*0.3162162162
        +(downsample(input.uv+step*3.2307692308)+downsample(input.uv-step*3.2307692308))*0.0702702703;
    return float4(value,0,0,1);
}
float4 blur_vertical(Vertex input):SV_Target0 {
    float2 step=parameters.xy;
    float value=entity_mask.SampleLevel(linear_clamp,input.uv,0).r*0.2270270270
        +(entity_mask.SampleLevel(linear_clamp,input.uv+step*1.3846153846,0).r+entity_mask.SampleLevel(linear_clamp,input.uv-step*1.3846153846,0).r)*0.3162162162
        +(entity_mask.SampleLevel(linear_clamp,input.uv+step*3.2307692308,0).r+entity_mask.SampleLevel(linear_clamp,input.uv-step*3.2307692308,0).r)*0.0702702703;
    return float4(value,0,0,1);
}
float sample_mask(float2 uv) {
    float4 value = entity_mask.Sample(linear_clamp, uv);
    return parameters.w < 0.5 ? value.r : value.g;
}
float4 overlay(Vertex input):SV_Target0 {
    uint width, height;
    entity_mask.GetDimensions(width, height);
    float center = sample_mask(input.uv);
    float2 radius = parameters.x / float2(width, height);
    float outline = 0;
    outline = max(outline, abs(center - sample_mask(input.uv + float2(radius.x, 0))));
    outline = max(outline, abs(center - sample_mask(input.uv - float2(radius.x, 0))));
    outline = max(outline, abs(center - sample_mask(input.uv + float2(0, radius.y))));
    outline = max(outline, abs(center - sample_mask(input.uv - float2(0, radius.y))));
    outline = max(outline, abs(center - sample_mask(input.uv + radius)));
    outline = max(outline, abs(center - sample_mask(input.uv - radius)));
    outline = max(outline, abs(center - sample_mask(input.uv + float2(radius.x, -radius.y))));
    outline = max(outline, abs(center - sample_mask(input.uv + float2(-radius.x, radius.y))));
    outline = step(0.01, outline);
    float4 result = 0;
    if (center > 0.01 && parameters.z > 0) result = float4(color.rgb, parameters.z);
    if (outline > 0 && parameters.y > 0) {
        float4 outline_color = float4(color.rgb, parameters.y);
        result = lerp(result, outline_color, outline_color.a);
    }
    // Keep the original silhouette kernel and skin pixels unchanged. The halo
    // occupies only pixels outside both the model and its existing outline.
    [branch] if(parameters.w>1.5) {
        if(center<=0.01 && outline==0) {
            float glow=saturate(glow_mask.SampleLevel(linear_clamp,input.uv,0).r*1.6)*parameters.y*2400.0;
            return float4(color.rgb*glow,0);
        }
        // Premultiplied core keeps its old alpha blend; zero-alpha halo pixels
        // add light without dimming the background or changing model pixels.
        result.rgb*=result.a;
    }
    return result;
}

float ghost_coverage(float2 uv) {
    if (any(uv < 0) || any(uv > 1)) return 0;
    return entity_mask.SampleLevel(linear_clamp, uv, 0).b;
}

float ghost_ring(float2 uv, float2 radius) {
    const float2 diagonal = radius * 0.707107;
    float side = max(ghost_coverage(uv + float2(radius.x, 0)), ghost_coverage(uv - float2(radius.x, 0)));
    side = max(side, max(ghost_coverage(uv + float2(0, radius.y)), ghost_coverage(uv - float2(0, radius.y))));
    float corner = max(ghost_coverage(uv + diagonal), ghost_coverage(uv - diagonal));
    corner = max(corner, max(ghost_coverage(uv + float2(diagonal.x, -diagonal.y)),
                             ghost_coverage(uv + float2(-diagonal.x, diagonal.y))));
    return max(side, corner);
}

float4 backtrack(Vertex input):SV_Target0 {
    const float4 ghost_translation = color;
    // Reproject the native silhouette using the recorded per-pixel depth where it is available.
    float2 direction = input.uv * ghost_translation.z - ghost_translation.xy;
    float inverse_w = ghost_translation.w;
    float2 uv = input.uv + direction * inverse_w;
    float anchor_fill = 0;
    if (all(uv >= 0) && all(uv <= 1)) {
        float4 mask = entity_mask.SampleLevel(linear_clamp, uv, 0);
        anchor_fill = mask.b;
        if (mask.b > 0.1) {
            float depth = mask.a / mask.b;
            inverse_w = depth / max(1.0 - depth, 0.01);
            uv = input.uv + direction * inverse_w;
        }
    }

    uint width, height;
    entity_mask.GetDimensions(width, height);
    const float2 pixel = max(1.0 + ghost_translation.z * inverse_w, 0.05) / float2(width, height);
    const float fill = ghost_coverage(uv);
    const float edge = saturate(ghost_ring(uv, 1.5 * pixel) - fill);
    const float near_glow = saturate(ghost_ring(uv, 3.0 * pixel) - fill);
    const float far_glow = saturate(ghost_ring(uv, 5.0 * pixel) - fill);
    // At an overlap, an inverse-depth sample can jump across a limb and leave a hole in the fill.
    const float overlap = ghost_coverage(input.uv);
    const float interior = max(fill, min(anchor_fill, overlap));
    const float fill_opacity = lerp(0.27, 0.42, overlap) * interior;
    const float opacity = saturate(fill_opacity + 0.66 * edge + 0.20 * near_glow + 0.07 * far_glow);
    return float4(lerp(float3(1.0, 0.36, 0.26), float3(1.0, 0.53, 0.45), edge), opacity);
}

// Chams Nebula seen from inside a player: trace each pixel to the inner wall of their box, so the space sits on
// real walls that turn with the camera, and light the box edges so the volume reads.
float nebula_cloud(float2 p, float time) {
    float cloud = 0.0;
    float amplitude = 0.5;
    float frequency = 1.0;
    [unroll] for (int octave = 0; octave < 4; ++octave) {
        cloud += amplitude * (0.5 + 0.5 * sin(p.x * frequency * 6.1 + sin(p.y * frequency * 4.3 + time * 0.15) * 2.0
            + octave * 1.7) * sin(p.y * frequency * 5.3 - time * 0.1 + octave));
        amplitude *= 0.5;
        frequency *= 2.1;
    }
    return cloud;
}

float4 nebula(Vertex input):SV_Target0 {
    float time = parameters.x;
    float2 offset = float2(input.position.x - parameters.z, parameters.w - input.position.y);
    float3 world_ray = normalize(float3(dot(ray_x.xyz, float3(offset, 1.0)), dot(ray_y.xyz, float3(offset, 1.0)),
                                        dot(ray_w.xyz, float3(offset, 1.0))));
    float3 relative = float3(ray_x.w, ray_y.w, ray_w.w) - part_center.xyz;
    // into the model cube's own frame, so a turned head or a swinging arm keeps its walls
    float3 eye = float3(dot(relative, part_x.xyz), dot(relative, part_y.xyz), dot(relative, part_z.xyz));
    float3 ray = float3(dot(world_ray, part_x.xyz), dot(world_ray, part_y.xyz), dot(world_ray, part_z.xyz));
    float3 half_extent = float3(part_x.w, part_y.w, part_z.w);
    float3 bound = ray > 0.0 ? half_extent : -half_extent;
    float3 travel = (bound - eye) / (abs(ray) > 1e-5 ? ray : 1e-5);
    travel = travel < 0.0 ? 1e5 : travel;
    float distance = min(travel.x, min(travel.y, travel.z));
    float3 hit = eye + ray * distance;
    bool on_x = travel.x <= travel.y && travel.x <= travel.z;
    bool on_y = !on_x && travel.y <= travel.z;
    float2 face = on_x ? hit.zy : (on_y ? hit.xz : hit.xy);
    float cloud = nebula_cloud(face * 1.6, time);
    float2 star_cell = floor(face * 28.0);
    float star_seed = frac(sin(dot(star_cell, float2(127.1, 311.7))) * 43758.5453);
    float star = star_seed > 0.975 ? 0.5 + 0.5 * sin(time * 2.0 + star_seed * 600.0) : 0.0;
    float3 deep = lerp(float3(0.03, 0.02, 0.09), color.rgb * 0.8, cloud * cloud);
    float3 space = deep + float3(0.95, 0.35, 0.65) * pow(cloud, 4.0) * 0.5 + star;
    float3 near = half_extent - abs(hit);
    float3 masked = on_x ? float3(1e5, near.yz) : (on_y ? float3(near.x, 1e5, near.z) : float3(near.xy, 1e5));
    float edge = min(masked.x, min(masked.y, masked.z));
    float edge_glow = exp(-edge * 90.0) + exp(-edge * 14.0) * 0.35;
    float depth = exp(-distance * 2.5);
    space = space * (0.45 + 0.55 * depth) + color.rgb * edge_glow * (0.6 + 0.4 * depth);
    return float4(saturate(space), parameters.y);
}
