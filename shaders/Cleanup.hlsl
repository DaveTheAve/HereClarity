// HereClarity compression cleanup.
//
// The cleanup pass is deliberately spatial and preserves source alpha. The
// implementation is tiled: each 8x8 workgroup loads its neighborhood once into
// groupshared memory, so adjacent pixels reuse the same samples instead of
// repeatedly fetching them from the full-resolution source texture.
//
// HCLR_ENABLE_* macros are compile-time shader permutations selected by the
// runtime. Disabled operations and their branches are compiled away.
#ifndef HCLR_ENABLE_DENOISE
#define HCLR_ENABLE_DENOISE 1
#endif
#ifndef HCLR_ENABLE_DEBAND
#define HCLR_ENABLE_DEBAND 1
#endif
#ifndef HCLR_ENABLE_DEBLOCK
#define HCLR_ENABLE_DEBLOCK 1
#endif
#ifndef HCLR_ENABLE_DERING
#define HCLR_ENABLE_DERING 1
#endif

#ifndef HCLR_EXTREME_CAPABLE
#define HCLR_EXTREME_CAPABLE 0
#endif

#if HCLR_EXTREME_CAPABLE
#define HCLR_TILE_RADIUS 4
#define HCLR_TILE_SIZE 16
#else
#define HCLR_TILE_RADIUS 1
#define HCLR_TILE_SIZE 10
#endif

cbuffer Constants : register(b0) {
  float2 InvSize;
  float DenoiseStrength;
  float DebandStrength;
  float DeblockStrength;
  float DeringStrength;
  uint2 OutputSize;
};

Texture2D<float4> InputTexture : register(t0);
RWTexture2D<float4> OutputTexture : register(u0);
groupshared float4 Tile[HCLR_TILE_SIZE][HCLR_TILE_SIZE];

float Luma(float3 c) {
  return dot(c, float3(0.2126, 0.7152, 0.0722));
}

float BoundaryWeight(uint coordinate, float strength, out bool towardNegative) {
  uint m4 = coordinate & 3u;
  uint m8 = coordinate & 7u;
  uint m16 = coordinate & 15u;
  bool before4 = (m4 == 0u);
  bool after4 = (m4 == 3u);
  bool before8 = (m8 == 0u);
  bool after8 = (m8 == 7u);
  bool before16 = (m16 == 0u);
  bool after16 = (m16 == 15u);
  const bool fineGrid = strength > 0.72 && (before4 || after4);
  towardNegative = before8 || before16 || (strength > 0.72 && before4);
  return (before8 || after8 || before16 || after16 || fineGrid) ? 1.0 : 0.0;
}

float3 ApplyBlockEdge(float3 value, float3 across, float localFlat,
                      float strength) {
  float delta = abs(Luma(value) - Luma(across));
  float aggressive = smoothstep(0.55, 1.0, saturate(strength));
  float seam = smoothstep(lerp(0.006, 0.002, aggressive),
                          lerp(0.020, 0.010, aggressive), delta) *
               (1.0 - smoothstep(lerp(0.070, 0.110, aggressive),
                                   lerp(0.160, 0.300, aggressive), delta));
  float effectiveFlat = max(localFlat, aggressive *
      (1.0 - smoothstep(0.12, 0.34, delta)));
  float mixAmount = saturate(strength) * seam * effectiveFlat *
                    lerp(0.72, 0.96, aggressive);
  return lerp(value, (value + across) * 0.5, mixAmount);
}

float4 TileSample(uint2 localId, int dx, int dy) {
  const int x = int(localId.x) + HCLR_TILE_RADIUS + dx;
  const int y = int(localId.y) + HCLR_TILE_RADIUS + dy;
  return Tile[y][x];
}

[numthreads(8, 8, 1)]
void mainCS(uint3 id : SV_DispatchThreadID,
            uint3 groupId : SV_GroupID,
            uint3 groupThreadId : SV_GroupThreadID,
            uint groupIndex : SV_GroupIndex) {
  // Every thread participates in the tile load and barrier, including threads
  // outside the image in the final partial workgroup. Coordinates are clamped,
  // matching the old LinearClamp sampling behavior at exact texel centers.
  const uint tileCount = HCLR_TILE_SIZE * HCLR_TILE_SIZE;
  for (uint index = groupIndex; index < tileCount; index += 64u) {
    const uint tx = index % HCLR_TILE_SIZE;
    const uint ty = index / HCLR_TILE_SIZE;
    int2 source = int2(groupId.xy * 8u) +
                  int2(int(tx) - HCLR_TILE_RADIUS,
                       int(ty) - HCLR_TILE_RADIUS);
    source.x = clamp(source.x, 0, int(OutputSize.x) - 1);
    source.y = clamp(source.y, 0, int(OutputSize.y) - 1);
    Tile[ty][tx] = InputTexture.Load(int3(source, 0));
  }
  GroupMemoryBarrierWithGroupSync();

  if (id.x >= OutputSize.x || id.y >= OutputSize.y) return;

  const uint2 localId = groupThreadId.xy;
  float4 center = TileSample(localId, 0, 0);
  float3 c = center.rgb;
  float3 n = TileSample(localId, 0, -1).rgb;
  float3 s = TileSample(localId, 0,  1).rgb;
  float3 w = TileSample(localId, -1, 0).rgb;
  float3 e = TileSample(localId,  1, 0).rgb;
#if HCLR_ENABLE_DENOISE || HCLR_ENABLE_DERING
  float3 nw = TileSample(localId, -1, -1).rgb;
  float3 ne = TileSample(localId,  1, -1).rgb;
  float3 sw = TileSample(localId, -1,  1).rgb;
  float3 se = TileSample(localId,  1,  1).rgb;
#endif

  float lc = Luma(c);
  float4 cardinalLuma = float4(Luma(n), Luma(s), Luma(w), Luma(e));
  float maxDelta = max(max(abs(cardinalLuma.x - lc), abs(cardinalLuma.y - lc)),
                       max(abs(cardinalLuma.z - lc), abs(cardinalLuma.w - lc)));
  float flat = 1.0 - smoothstep(0.012, 0.085, maxDelta);
  float3 cleaned = c;

#if HCLR_ENABLE_DENOISE
  float sigma = lerp(0.012, 0.060, saturate(DenoiseStrength));
  float3 sum = c;
  float weightSum = 1.0;
  float3 samples[8] = {n, s, w, e, nw, ne, sw, se};
  [unroll] for (int i = 0; i < 8; ++i) {
    float delta = abs(Luma(samples[i]) - lc);
    float weight = exp2(-delta / max(sigma, 0.001));
    sum += samples[i] * weight;
    weightSum += weight;
  }
  float3 denoised = sum / weightSum;
  float denoiseAggressive = smoothstep(0.55, 1.0, saturate(DenoiseStrength));
  float expandedFlat = max(flat, denoiseAggressive *
      (1.0 - smoothstep(0.10, 0.32, maxDelta)));
  float denoiseMix = saturate(DenoiseStrength) * expandedFlat *
                     lerp(0.78, 0.97, denoiseAggressive);
  cleaned = lerp(c, denoised, denoiseMix);
#endif

#if HCLR_ENABLE_DEBLOCK
  bool xNegative = false;
  bool yNegative = false;
  float xBoundary = BoundaryWeight(id.x, DeblockStrength, xNegative);
  float yBoundary = BoundaryWeight(id.y, DeblockStrength, yNegative);
  if (xBoundary > 0.0) {
    float3 acrossX = xNegative ? w : e;
    cleaned = ApplyBlockEdge(cleaned, acrossX, flat, DeblockStrength);
  }
  if (yBoundary > 0.0) {
    float3 acrossY = yNegative ? n : s;
    cleaned = ApplyBlockEdge(cleaned, acrossY, flat, DeblockStrength);
  }
#endif

#if HCLR_ENABLE_DEBAND
  float3 crossAverage = (n + s + w + e) * 0.25;
  float debandAggressive = smoothstep(0.55, 1.0, saturate(DebandStrength));
  float bandMask = 1.0 - smoothstep(
      lerp(0.004, 0.002, debandAggressive),
      lerp(0.038, 0.120, debandAggressive), maxDelta);
  float debandMix = saturate(DebandStrength) * bandMask *
                    lerp(0.62, 0.92, debandAggressive);
  cleaned = lerp(cleaned, crossAverage, debandMix);
#endif

#if HCLR_ENABLE_DERING
  float3 localMin = min(min(min(n, s), min(w, e)), min(min(nw, ne), min(sw, se)));
  float3 localMax = max(max(max(n, s), max(w, e)), max(max(nw, ne), max(sw, se)));
  float deringAggressive = smoothstep(0.55, 1.0, saturate(DeringStrength));
  float allowance = lerp(0.045, 0.0, saturate(DeringStrength));
  float3 clamped = clamp(cleaned, localMin - allowance, localMax + allowance);
  float edgeZone = smoothstep(0.018, 0.110, maxDelta);
  cleaned = lerp(cleaned, clamped,
                 saturate(DeringStrength) * edgeZone *
                 lerp(0.70, 0.96, deringAggressive));
#endif

#if HCLR_EXTREME_CAPABLE
  float allMax = min(min(DenoiseStrength, DebandStrength),
                     min(DeblockStrength, DeringStrength));
  if (allMax > 0.995) {
    float3 n2 = TileSample(localId, 0, -2).rgb;
    float3 s2 = TileSample(localId, 0,  2).rgb;
    float3 w2 = TileSample(localId, -2, 0).rgb;
    float3 e2 = TileSample(localId,  2, 0).rgb;
    float3 n4 = TileSample(localId, 0, -4).rgb;
    float3 s4 = TileSample(localId, 0,  4).rgb;
    float3 w4 = TileSample(localId, -4, 0).rgb;
    float3 e4 = TileSample(localId,  4, 0).rgb;
    float3 unmistakable =
        (c + n + s + w + e + nw + ne + sw + se +
         n2 + s2 + w2 + e2 + n4 + s4 + w4 + e4) / 17.0;
    cleaned = lerp(cleaned, unmistakable, 0.92);
  }
#endif

  OutputTexture[id.xy] = float4(saturate(cleaned), center.a);
}
