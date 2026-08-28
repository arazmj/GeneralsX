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

#include "W3DDevice/GameClient/ModernGraphicsSettings.h"

#include "Common/OptionPreferences.h"

// GeneralsX @feature Copilot 25/08/2026 Snapshot opt-in renderer settings at device initialization.
ModernGraphicsSettings::ModernGraphicsSettings() :
	m_enabled(FALSE),
	m_postProcessAAMode(POST_PROCESS_AA_OFF),
	m_toneMappingMode(TONE_MAPPING_OFF),
	m_bloomQuality(BLOOM_OFF),
	m_colorGradingEnabled(FALSE),
	m_ssaoEnabled(FALSE),
	m_bloomIntensity(0.35f),
	m_bloomThreshold(0.70f),
	m_colorExposure(1.0f),
	m_colorContrast(1.0f),
	m_colorSaturation(1.0f),
	m_gpuBudgetMs(1.5f)
{
	OptionPreferences preferences;
	m_enabled = preferences.getModernGraphicsEnabled();
	m_colorGradingEnabled = preferences.getModernColorGradingEnabled();
	m_ssaoEnabled = preferences.getModernSsaoEnabled();
	m_bloomIntensity = preferences.getModernBloomIntensity();
	m_bloomThreshold = preferences.getModernBloomThreshold();
	m_colorExposure = preferences.getModernColorExposure();
	m_colorContrast = preferences.getModernColorContrast();
	m_colorSaturation = preferences.getModernColorSaturation();
	m_gpuBudgetMs = preferences.getModernGraphicsGpuBudgetMs();

	if (preferences.getModernPostProcessAAMode() == OptionPreferences::ModernPostProcessAAMode_FXAA)
	{
		m_postProcessAAMode = POST_PROCESS_AA_FXAA;
	}
	if (preferences.getModernToneMappingMode() == OptionPreferences::ModernToneMappingMode_ACES)
	{
		m_toneMappingMode = TONE_MAPPING_ACES;
	}

	switch (preferences.getModernBloomQuality())
	{
		case OptionPreferences::ModernBloomQuality_LOW:
			m_bloomQuality = BLOOM_LOW;
			break;
		case OptionPreferences::ModernBloomQuality_MEDIUM:
			m_bloomQuality = BLOOM_MEDIUM;
			break;
		case OptionPreferences::ModernBloomQuality_HIGH:
			m_bloomQuality = BLOOM_HIGH;
			break;
		default:
			m_bloomQuality = BLOOM_OFF;
			break;
	}
}
