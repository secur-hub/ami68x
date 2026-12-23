// in_size: the first texture's; out_size, out_pos: the target's part drawn into;
// src_size: the game's picture; K: the numbers of the pass (gpu_d3d11.c)
cbuffer Params : register(b0) { float2 in_size; float2 out_size; float2 src_size; float2 out_pos; float4 K[4]; };
SamplerState smp_point : register(s0);
SamplerState smp_linear : register(s1);
#line 1
