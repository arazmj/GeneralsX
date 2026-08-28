/*
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
*/

#pragma once

#include "Lib/BaseType.h"

struct ModernGraphicsViewport
{
	Real inverseTargetWidth;
	Real inverseTargetHeight;
	Real u0;
	Real v0;
	Real u1;
	Real v1;
	Real clampU0;
	Real clampV0;
	Real clampU1;
	Real clampV1;
};

Bool CalculateModernGraphicsViewport(
	Int targetWidth,
	Int targetHeight,
	Int x,
	Int y,
	Int width,
	Int height,
	ModernGraphicsViewport *viewport);

// GeneralsX @feature Copilot 25/08/2026 Calculate bounded reduced-resolution post-process targets.
Bool CalculateModernGraphicsReducedSize(
	Int width,
	Int height,
	Int divisor,
	Int *reducedWidth,
	Int *reducedHeight);
