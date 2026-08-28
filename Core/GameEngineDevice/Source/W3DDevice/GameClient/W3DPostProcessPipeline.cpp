/*
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
*/

#include "W3DDevice/GameClient/W3DPostProcessPipeline.h"

#include <stdio.h>

static const char *GetBloomQualityName(ModernGraphicsSettings::BloomQuality quality)
{
	switch (quality)
	{
		case ModernGraphicsSettings::BLOOM_LOW:
			return "low";
		case ModernGraphicsSettings::BLOOM_MEDIUM:
			return "medium";
		case ModernGraphicsSettings::BLOOM_HIGH:
			return "high";
		default:
			return "off";
	}
}

W3DPostProcessPipeline::W3DPostProcessPipeline() :
	m_enabled(false),
	m_loggedFailure(false)
{
}

void W3DPostProcessPipeline::initialize(void *d3d8Device)
{
	shutdown();
	m_settings = ModernGraphicsSettings();
	Bool requested = m_settings.hasAnyRequestedEffect();
	Bool backendReady = requested && m_backend.initialize(d3d8Device, m_settings);
	m_enabled = backendReady && m_settings.hasColorEffects();

	if (requested && !backendReady) {
		DEBUG_LOG(("Modern graphics unavailable: %s\n", m_backend.getLastError()));
		fprintf(stderr, "WARNING: Modern graphics unavailable: %s\n", m_backend.getLastError());
		fflush(stderr);
		m_loggedFailure = true;
		return;
	}

	if (backendReady && m_settings.isSsaoRequested() && !m_backend.isSsaoAvailable()) {
		DEBUG_LOG(("%s\n", m_backend.getSsaoStatusReason()));
		fprintf(stderr, "INFO: %s\n", m_backend.getSsaoStatusReason());
		fflush(stderr);
	}

	if (m_enabled) {
		// GeneralsX @feature Copilot 25/08/2026 Report the complete opt-in world post-process configuration.
		DEBUG_LOG((
			"Modern graphics enabled: FXAA %s, ACES %s, grading %s, bloom %s, GPU timing %s, %.2f ms budget.\n",
			m_settings.isFxaaEnabled() ? "on" : "off",
			m_settings.isToneMappingEnabled() ? "on" : "off",
			m_settings.isColorGradingEnabled() ? "on" : "off",
			GetBloomQualityName(m_settings.getBloomQuality()),
			m_backend.isTimingAvailable() ? "available" : "unavailable",
			m_settings.getGpuBudgetMs()));
		fprintf(stderr,
			"INFO: Modern graphics enabled: FXAA %s, ACES %s, grading %s, bloom %s, GPU timing %s, %.2f ms budget.\n",
			m_settings.isFxaaEnabled() ? "on" : "off",
			m_settings.isToneMappingEnabled() ? "on" : "off",
			m_settings.isColorGradingEnabled() ? "on" : "off",
			GetBloomQualityName(m_settings.getBloomQuality()),
			m_backend.isTimingAvailable() ? "available" : "unavailable",
			m_settings.getGpuBudgetMs());
		fflush(stderr);
	}
}

void W3DPostProcessPipeline::shutdown()
{
	m_backend.shutdown();
	m_enabled = false;
	m_loggedFailure = false;
}

void W3DPostProcessPipeline::renderWorld(Int x, Int y, Int width, Int height)
{
	if (!m_enabled || width <= 0 || height <= 0) {
		return;
	}

	if (!m_backend.renderWorld(x, y, width, height)) {
		if (!m_loggedFailure) {
			DEBUG_LOG(("Modern graphics disabled: %s\n", m_backend.getLastError()));
			fprintf(stderr, "ERROR: Modern graphics disabled: %s\n", m_backend.getLastError());
			fflush(stderr);
			m_loggedFailure = true;
		}
		m_enabled = false;
		return;
	}

	if (m_backend.exceededBudget()) {
		DEBUG_LOG(("Modern graphics disabled after sustained GPU budget overruns (median %.2f ms, p95 %.2f ms).\n",
			m_backend.getLastMedianGpuMs(),
			m_backend.getLastP95GpuMs()));
		fprintf(stderr,
			"WARNING: Modern graphics disabled after sustained GPU budget overruns (median %.2f ms, p95 %.2f ms).\n",
			m_backend.getLastMedianGpuMs(),
			m_backend.getLastP95GpuMs());
		fflush(stderr);
		m_enabled = false;
	}
}
