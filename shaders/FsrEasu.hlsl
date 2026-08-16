// HereClarity wrapper around AMD FidelityFX FSR 1 EASU.
// AMD FidelityFX source is fetched at build time under its MIT license.
cbuffer Constants : register(b0) {
  uint4 Const0;
  uint4 Const1;
  uint4 Const2;
  uint4 Const3;
  uint4 Meta; // x=output width, y=output height
};

#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"

Texture2D<float4> InputTexture : register(t0);
SamplerState LinearClamp : register(s0);
RWTexture2D<float4> OutputTexture : register(u0);

#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p) { return InputTexture.GatherRed(LinearClamp, p, int2(0, 0)); }
AF4 FsrEasuGF(AF2 p) { return InputTexture.GatherGreen(LinearClamp, p, int2(0, 0)); }
AF4 FsrEasuBF(AF2 p) { return InputTexture.GatherBlue(LinearClamp, p, int2(0, 0)); }
#include "ffx_fsr1.h"

void FilterPixel(uint2 position) {
  if (position.x >= Meta.x || position.y >= Meta.y) return;
  AF3 color;
  FsrEasuF(color, position, Const0, Const1, Const2, Const3);
  const float2 uv = (float2(position) + 0.5) / float2(Meta.xy);
  const float alpha = InputTexture.SampleLevel(LinearClamp, uv, 0).a;
  OutputTexture[position] = float4(saturate(color), alpha);
}

[numthreads(64, 1, 1)]
void mainCS(uint3 localId : SV_GroupThreadID, uint3 groupId : SV_GroupID) {
  AU2 p = ARmp8x8(localId.x) + AU2(groupId.x << 4u, groupId.y << 4u);
  FilterPixel(p);
  p.x += 8u;
  FilterPixel(p);
  p.y += 8u;
  FilterPixel(p);
  p.x -= 8u;
  FilterPixel(p);
}
