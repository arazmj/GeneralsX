/*
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
*/

#pragma once

#include "W3DDevice/GameClient/D3D9InteropBackend.h"
#include "W3DDevice/GameClient/ModernGraphicsSettings.h"

class W3DPostProcessPipeline
{
public:
	W3DPostProcessPipeline();

	void initialize(void *d3d8Device);
	void shutdown();
	void renderWorld(Int x, Int y, Int width, Int height);

private:
	ModernGraphicsSettings m_settings;
	D3D9InteropBackend m_backend;
	Bool m_enabled;
	Bool m_loggedFailure;
};
