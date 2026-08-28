// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reduced-resolution soft-knee bloom extraction from an sRGB LDR scene.

sampler SceneSampler : register(s0);

float4 SceneTexelSize : register(c0);
float4 ViewportUv : register(c1);
float4 BloomFilter : register(c2);
float4 LuminanceWeights : register(c3);

float4 Main(float2 uv : TEXCOORD0) : COLOR0
{
	float2 offset = SceneTexelSize.xy * BloomFilter.z;
	float3 color =
		tex2D(SceneSampler, clamp(uv + float2(-offset.x, -offset.y), ViewportUv.xy, ViewportUv.zw)).rgb +
		tex2D(SceneSampler, clamp(uv + float2(offset.x, -offset.y), ViewportUv.xy, ViewportUv.zw)).rgb +
		tex2D(SceneSampler, clamp(uv + float2(-offset.x, offset.y), ViewportUv.xy, ViewportUv.zw)).rgb +
		tex2D(SceneSampler, clamp(uv + float2(offset.x, offset.y), ViewportUv.xy, ViewportUv.zw)).rgb;
	color *= 0.25;
	float brightness = dot(color, LuminanceWeights.rgb);
	float soft = brightness - BloomFilter.x + BloomFilter.y;
	soft = clamp(soft, 0.0, 2.0 * BloomFilter.y);
	soft = soft * soft / max(4.0 * BloomFilter.y, 0.0001);
	float contribution = max(brightness - BloomFilter.x, soft) / max(brightness, 0.0001);
	return float4(color * saturate(contribution), 0.0);
}
