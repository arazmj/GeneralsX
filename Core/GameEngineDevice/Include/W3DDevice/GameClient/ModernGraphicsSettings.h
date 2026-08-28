/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	merchantability or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#pragma once

#include "Lib/BaseType.h"

// GeneralsX @feature Copilot 25/08/2026 Keep modern renderer policy independent from backend API types.
class ModernGraphicsSettings
{
public:
	enum PostProcessAAMode CPP_11(: Int)
	{
		POST_PROCESS_AA_OFF = 0,
		POST_PROCESS_AA_FXAA
	};

	enum ToneMappingMode CPP_11(: Int)
	{
		TONE_MAPPING_OFF = 0,
		TONE_MAPPING_ACES
	};

	enum BloomQuality CPP_11(: Int)
	{
		BLOOM_OFF = 0,
		BLOOM_LOW,
		BLOOM_MEDIUM,
		BLOOM_HIGH
	};

	ModernGraphicsSettings();

	Bool isEnabled() const { return m_enabled; }
	Bool isFxaaEnabled() const { return m_enabled && m_postProcessAAMode == POST_PROCESS_AA_FXAA; }
	Bool isToneMappingEnabled() const { return m_enabled && m_toneMappingMode == TONE_MAPPING_ACES; }
	Bool isBloomEnabled() const { return m_enabled && m_bloomQuality != BLOOM_OFF; }
	Bool isColorGradingEnabled() const { return m_enabled && m_colorGradingEnabled; }
	Bool isSsaoRequested() const { return m_enabled && m_ssaoEnabled; }
	Bool hasColorEffects() const
	{
		return isFxaaEnabled() || isToneMappingEnabled() || isBloomEnabled() || isColorGradingEnabled();
	}
	Bool hasAnyRequestedEffect() const { return hasColorEffects() || isSsaoRequested(); }
	PostProcessAAMode getPostProcessAAMode() const { return m_postProcessAAMode; }
	ToneMappingMode getToneMappingMode() const { return m_toneMappingMode; }
	BloomQuality getBloomQuality() const { return m_bloomQuality; }
	Real getBloomIntensity() const { return m_bloomIntensity; }
	Real getBloomThreshold() const { return m_bloomThreshold; }
	Real getColorExposure() const { return m_colorExposure; }
	Real getColorContrast() const { return m_colorContrast; }
	Real getColorSaturation() const { return m_colorSaturation; }
	Real getGpuBudgetMs() const { return m_gpuBudgetMs; }

private:
	Bool m_enabled;
	PostProcessAAMode m_postProcessAAMode;
	ToneMappingMode m_toneMappingMode;
	BloomQuality m_bloomQuality;
	Bool m_colorGradingEnabled;
	Bool m_ssaoEnabled;
	Real m_bloomIntensity;
	Real m_bloomThreshold;
	Real m_colorExposure;
	Real m_colorContrast;
	Real m_colorSaturation;
	Real m_gpuBudgetMs;
};
