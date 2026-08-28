// SPDX-License-Identifier: GPL-3.0-or-later
//
// World-only linear FXAA, LDR-safe ACES-fitted tone mapping, color grading,
// and reduced-resolution bloom composition. The source alpha is preserved.

sampler SceneSampler : register(s0);
sampler BloomSampler : register(s1);

float4 TargetSize : register(c0);
float4 ViewportUv : register(c1);
float4 FxaaQuality : register(c2);
float4 LuminanceWeights : register(c3);
float4 ColorGrade : register(c4);
float4 BloomParams : register(c5);

float4 Main(float2 sceneUv : TEXCOORD0, float2 bloomUv : TEXCOORD1) : COLOR0
{
	float4 center = tex2D(SceneSampler, clamp(sceneUv, ViewportUv.xy, ViewportUv.zw));
	if (FxaaQuality.w >= 0.5) {
		float3 north = tex2D(
			SceneSampler,
			clamp(sceneUv + float2(0.0, -TargetSize.y), ViewportUv.xy, ViewportUv.zw)).rgb;
		float3 south = tex2D(
			SceneSampler,
			clamp(sceneUv + float2(0.0, TargetSize.y), ViewportUv.xy, ViewportUv.zw)).rgb;
		float3 east = tex2D(
			SceneSampler,
			clamp(sceneUv + float2(TargetSize.x, 0.0), ViewportUv.xy, ViewportUv.zw)).rgb;
		float3 west = tex2D(
			SceneSampler,
			clamp(sceneUv + float2(-TargetSize.x, 0.0), ViewportUv.xy, ViewportUv.zw)).rgb;

		float lumaCenter = dot(center.rgb, LuminanceWeights.rgb);
		float lumaNorth = dot(north, LuminanceWeights.rgb);
		float lumaSouth = dot(south, LuminanceWeights.rgb);
		float lumaEast = dot(east, LuminanceWeights.rgb);
		float lumaWest = dot(west, LuminanceWeights.rgb);
		float lumaMin = min(lumaCenter, min(min(lumaNorth, lumaSouth), min(lumaEast, lumaWest)));
		float lumaMax = max(lumaCenter, max(max(lumaNorth, lumaSouth), max(lumaEast, lumaWest)));
		float lumaRange = lumaMax - lumaMin;
		float edgeThreshold = max(FxaaQuality.z, lumaMax * FxaaQuality.y);

		if (lumaRange >= edgeThreshold) {
			float horizontalGradient = abs(lumaNorth + lumaSouth - 2.0 * lumaCenter);
			float verticalGradient = abs(lumaEast + lumaWest - 2.0 * lumaCenter);
			float2 edgeTangent = horizontalGradient >= verticalGradient
				? float2(TargetSize.x, 0.0)
				: float2(0.0, TargetSize.y);

			float3 nearA = tex2D(
				SceneSampler,
				clamp(sceneUv - edgeTangent * 0.5, ViewportUv.xy, ViewportUv.zw)).rgb;
			float3 nearB = tex2D(
				SceneSampler,
				clamp(sceneUv + edgeTangent * 0.5, ViewportUv.xy, ViewportUv.zw)).rgb;
			float3 farA = tex2D(
				SceneSampler,
				clamp(sceneUv - edgeTangent * 1.5, ViewportUv.xy, ViewportUv.zw)).rgb;
			float3 farB = tex2D(
				SceneSampler,
				clamp(sceneUv + edgeTangent * 1.5, ViewportUv.xy, ViewportUv.zw)).rgb;
			float3 directionalColor = (nearA + nearB) * 0.375 + (farA + farB) * 0.125;

			float lumaAverage = (lumaNorth + lumaSouth + lumaEast + lumaWest + lumaCenter) * 0.2;
			float subpixel = saturate(abs(lumaAverage - lumaCenter) / max(lumaRange, FxaaQuality.z));
			subpixel = subpixel * subpixel * (3.0 - 2.0 * subpixel);
			float edgeBlend = saturate((lumaRange - edgeThreshold) / max(lumaRange, FxaaQuality.z));
			float blend = max(edgeBlend * 0.5, subpixel * FxaaQuality.x);
			center.rgb = lerp(center.rgb, directionalColor, blend);
		}
	}

	float4 scene = center;
	float3 color = max(scene.rgb + tex2D(BloomSampler, saturate(bloomUv)).rgb * BloomParams.x, 0.0);
	color *= ColorGrade.x;

	if (ColorGrade.w > 0.5) {
		float3 acesColor = saturate(
			(color * (2.51 * color + 0.03)) /
			(color * (2.43 * color + 0.59) + 0.14));
		float3 exposureWhite = ColorGrade.xxx;
		float3 acesWhite = max(
			saturate(
				(exposureWhite * (2.51 * exposureWhite + 0.03)) /
				(exposureWhite * (2.43 * exposureWhite + 0.59) + 0.14)),
			0.0001);
		color = saturate(acesColor / acesWhite);
	}

	float luma = dot(color, LuminanceWeights.rgb);
	color = lerp(luma.xxx, color, ColorGrade.z);
	color = max((color - 0.18) * ColorGrade.y + 0.18, 0.0);
	return float4(saturate(color), scene.a);
}
