cbuffer MaskParameters : register(b1) { float4 native_parameters[CHAMS_BUFFER_SIZE]; };
struct Pixel { float4 color:SV_Target0; float depth:SV_Depth; };
Pixel main(float4 original_color:COLOR0, float3 world_position:TEXCOORD3, float4 position:SV_Position) {
    float4 control = native_parameters[CHAMS_OVERLAY_INDEX];
    uint flags = (uint)floor(control.x / 2.0);
    // UI previews have a separate projection/target, and never enter the world mask.
    clip(control.w < -1023.5 && control.w > -65536.0 && (flags & 11) != 0 ? 1.0 : -1.0);
    clip(original_color.a - 0.01);
    clip(1.0e30 - abs(world_position));
    Pixel result;
    bool backtrack = (flags & 8) != 0;
    // MAX blending keeps the nearest BackTrack sample's inverse W for reprojection.
    float depth = backtrack ? position.w / (1.0 + position.w) : 0.0;
    result.color = float4((flags & 1) != 0, (flags & 2) != 0, backtrack, depth);
    result.depth = position.z;
    return result;
}
