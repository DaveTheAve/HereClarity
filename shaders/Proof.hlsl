// Visual proof modes for HereClarity.
// t0 is the original video texture; t1 is the processed texture. The output
// intentionally preserves alpha from the processed path.
cbuffer Constants : register(b0) {
  float2 OriginalInvSize;
  float2 ProcessedInvSize;
  uint2 OutputSize;
  uint Mode;              // 1=split, 2=difference heatmap, 3=flicker
  float SplitPosition;
  float DifferenceGain;
  float FlickerPhase;     // 0..1
  float2 Padding;
};

Texture2D<float4> OriginalTexture : register(t0);
Texture2D<float4> ProcessedTexture : register(t1);
SamplerState LinearClamp : register(s0);
RWTexture2D<float4> OutputTexture : register(u0);

float3 Heatmap(float amount) {
  // Magnitude legend:
  // black=none, navy=trace, blue=subtle, cyan=low, green=moderate,
  // yellow=strong, orange=heavy, red=extreme, white=clipped/extreme.
  amount = saturate(amount);
  const float3 c0 = float3(0.00, 0.00, 0.00);
  const float3 c1 = float3(0.02, 0.05, 0.22);
  const float3 c2 = float3(0.05, 0.20, 0.95);
  const float3 c3 = float3(0.00, 0.95, 1.00);
  const float3 c4 = float3(0.10, 0.90, 0.28);
  const float3 c5 = float3(1.00, 0.90, 0.05);
  const float3 c6 = float3(1.00, 0.40, 0.00);
  const float3 c7 = float3(1.00, 0.02, 0.02);
  const float3 c8 = float3(1.00, 1.00, 1.00);

  if (amount < 0.10) return lerp(c0, c1, amount / 0.10);
  if (amount < 0.22) return lerp(c1, c2, (amount - 0.10) / 0.12);
  if (amount < 0.36) return lerp(c2, c3, (amount - 0.22) / 0.14);
  if (amount < 0.50) return lerp(c3, c4, (amount - 0.36) / 0.14);
  if (amount < 0.65) return lerp(c4, c5, (amount - 0.50) / 0.15);
  if (amount < 0.79) return lerp(c5, c6, (amount - 0.65) / 0.14);
  if (amount < 0.92) return lerp(c6, c7, (amount - 0.79) / 0.13);
  return lerp(c7, c8, (amount - 0.92) / 0.08);
}

[numthreads(8, 8, 1)]
void mainCS(uint3 id : SV_DispatchThreadID) {
  if (id.x >= OutputSize.x || id.y >= OutputSize.y) return;

  float2 uv = (float2(id.xy) + 0.5) / float2(OutputSize);
  float4 original = OriginalTexture.SampleLevel(LinearClamp, uv, 0);
  float4 processed = ProcessedTexture.SampleLevel(LinearClamp, uv, 0);
  float4 output = processed;

  if (Mode == 1u) {
    // A resolution-aware divider remains visible after HereSphere projects a
    // 4K/6K/8K source onto the desktop or HMD. White core + cyan shoulders.
    float distancePixels = abs(uv.x - SplitPosition) * float(OutputSize.x);
    float shoulder = clamp(float(OutputSize.x) * 0.0016, 6.0, 12.0);
    if (distancePixels <= 1.5) {
      output = float4(1.0, 1.0, 1.0, processed.a);
    } else if (distancePixels <= shoulder) {
      output = float4(0.0, 0.95, 1.0, processed.a);
    } else {
      output = uv.x < SplitPosition ? original : processed;
    }
  } else if (Mode == 2u) {
    float3 delta = abs(processed.rgb - original.rgb);
    float peak = max(delta.r, max(delta.g, delta.b));
    float lumaDelta = abs(dot(processed.rgb - original.rgb,
                              float3(0.2126, 0.7152, 0.0722)));
    float signal = max(peak, lumaDelta * 1.35) * DifferenceGain;

    // Log-style expansion spreads subtle real edits across multiple colors
    // instead of painting every non-zero pixel the same blue. Truly unchanged
    // pixels remain black/dark gray so the map has an obvious zero baseline.
    float amount = signal < 0.0015
        ? 0.0
        : saturate(log2(1.0 + signal * 64.0) / 6.0);
    float originalLuma = dot(original.rgb, float3(0.2126, 0.7152, 0.0722));
    float3 orientation = originalLuma.xxx * 0.10;
    float visibility = smoothstep(0.055, 0.16, amount);
    output = float4(lerp(orientation, Heatmap(amount), visibility), processed.a);
  } else if (Mode == 3u) {
    output = FlickerPhase < 0.5 ? original : processed;
  }

  OutputTexture[id.xy] = float4(saturate(output.rgb), processed.a);
}
