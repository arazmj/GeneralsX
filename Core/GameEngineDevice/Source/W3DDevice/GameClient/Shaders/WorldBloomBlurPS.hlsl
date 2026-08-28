// SPDX-License-Identifier: GPL-3.0-or-later
//
// Separable five-tap Gaussian blur for linear reduced-resolution bloom.

sampler BloomSampler : register(s0);

float4 BloomTexel : register(c0);
float4 BlurParams : register(c1);

float4 Main(float2 uv : TEXCOORD0) : COLOR0
{
	float2 direction = BloomTexel.xy * BloomTexel.zw * BlurParams.x;
	float3 color = tex2D(BloomSampler, uv).rgb * 0.227027;
	color += tex2D(BloomSampler, uv + direction * 1.384615).rgb * 0.316216;
	color += tex2D(BloomSampler, uv - direction * 1.384615).rgb * 0.316216;
	color += tex2D(BloomSampler, uv + direction * 3.230769).rgb * 0.070270;
	color += tex2D(BloomSampler, uv - direction * 3.230769).rgb * 0.070270;
	return float4(color, 0.0);
}
