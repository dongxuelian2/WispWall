// WispWall pixel shader. All positions are in render pixels, origin at top left.
cbuffer Scene : register(b0) {
    float2 resolution;
    float time;      // playback seconds, held on pause
    float audio;     // 0..1, zero unless loopback is enabled
    float2 mouse;    // last desktop cursor position, initially screen center
};

float4 main(float4 position : SV_Position) : SV_Target {
    float2 p = (position.xy - .5 * resolution) / resolution.y;
    float2 focus = .55 * (mouse - .5 * resolution) / resolution.y;
    float radius = length(p - focus);
    float phase = 52 * radius - 2.4 * time + 1.3 * sin(4*p.x + time);
    float rings = .5 + .5 * cos(phase + .8 * sin(2*phase));
    float glow = exp2(-4*radius) * (.44 + .56*rings) * (1 + .8*audio);
    float3 hue = lerp(float3(.18,.73,.84), float3(.77,.49,.97),
                       .5 + .5 * sin(6*p.x + .4*time));
    return float4(float3(.026,.054,.125) + hue*glow, 1);
}
