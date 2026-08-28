/*
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
*/

#pragma once

#include "Lib/BaseType.h"

class ModernGraphicsSettings;

class D3D9InteropBackend
{
public:
	D3D9InteropBackend();
	~D3D9InteropBackend();

	Bool initialize(void *d3d8Device, const ModernGraphicsSettings &settings);
	void shutdown();
	Bool renderWorld(Int x, Int y, Int width, Int height);

	Bool isAvailable() const;
	Bool isTimingAvailable() const;
	Bool isSsaoAvailable() const;
	Bool exceededBudget() const;
	Real getLastMedianGpuMs() const;
	Real getLastP95GpuMs() const;
	const char *getLastError() const;
	const char *getSsaoStatusReason() const;

private:
	D3D9InteropBackend(const D3D9InteropBackend &);
	D3D9InteropBackend &operator=(const D3D9InteropBackend &);

	class Impl;
	Impl *m_impl;
};
