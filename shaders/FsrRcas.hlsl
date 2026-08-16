// HereClarity wrapper around AMD FidelityFX FSR 1 RCAS.
cbuffer Constants : register(b0) {
  uint4 Const0;
  uint4 Padding0;
  uint4 Padding1;
  uint4 Padding2;
  uint4 Meta; // x=output width, y=output height
};

#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"

Texture2D<float4> InputTexture : register(t0);
RWTexture2D<float4> OutputTexture : register(u0);

#define FSR_RCAS_F 1
#define FSR_RCAS_DENOISE 1
AF4 FsrRcasLoadF(ASU2 p) {
  int2 q = clamp(int2(p), int2(0, 0), int2(Meta.xy) - 1);
  return InputTexture.Load(int3(q, 0));
}
void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}
#include "ffx_fsr1.h"

void FilterPixel(uint2 position) {
  if (position.x >= Meta.x || position.y >= Meta.y) return;
  AF3 color;
  FsrRcasF(color.r, color.g, color.b, position, Const0);
  const float alpha = InputTexture.Load(int3(position, 0)).a;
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
