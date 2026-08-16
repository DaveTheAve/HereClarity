cbuffer DebugTintConstants : register(b0)
{
    uint2 OutputSize;
    float TintStrength;
    float Padding;
};

Texture2D<float4> InputTexture : register(t0);
RWTexture2D<float4> OutputTexture : register(u0);

// Diagnostic red overlay: preserve the original image and alpha, then blend a
// translucent red layer over it. This is intentionally obvious without hiding
// the video underneath.
[numthreads(8, 8, 1)]
void mainCS(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= OutputSize.x || id.y >= OutputSize.y) return;
    float4 src = InputTexture.Load(int3(id.xy, 0));
    float3 tinted = lerp(src.rgb, float3(1.0, 0.0, 0.0), saturate(TintStrength));
    OutputTexture[id.xy] = float4(tinted, src.a);
}
