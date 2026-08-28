/*
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
*/

#include "W3DDevice/GameClient/ModernGraphicsMath.h"

Bool CalculateModernGraphicsViewport(
	Int targetWidth,
	Int targetHeight,
	Int x,
	Int y,
	Int width,
	Int height,
	ModernGraphicsViewport *viewport)
{
	if (viewport == nullptr ||
		targetWidth <= 0 ||
		targetHeight <= 0 ||
		x < 0 ||
		y < 0 ||
		width <= 0 ||
		height <= 0 ||
		width > targetWidth - x ||
		height > targetHeight - y) {
		return false;
	}

	const Real inverseWidth = 1.0f / static_cast<Real>(targetWidth);
	const Real inverseHeight = 1.0f / static_cast<Real>(targetHeight);
	viewport->inverseTargetWidth = inverseWidth;
	viewport->inverseTargetHeight = inverseHeight;
	viewport->u0 = static_cast<Real>(x) * inverseWidth;
	viewport->v0 = static_cast<Real>(y) * inverseHeight;
	viewport->u1 = static_cast<Real>(x + width) * inverseWidth;
	viewport->v1 = static_cast<Real>(y + height) * inverseHeight;
	viewport->clampU0 = (static_cast<Real>(x) + 0.5f) * inverseWidth;
	viewport->clampV0 = (static_cast<Real>(y) + 0.5f) * inverseHeight;
	viewport->clampU1 = (static_cast<Real>(x + width) - 0.5f) * inverseWidth;
	viewport->clampV1 = (static_cast<Real>(y + height) - 0.5f) * inverseHeight;
	return true;
}

Bool CalculateModernGraphicsReducedSize(
	Int width,
	Int height,
	Int divisor,
	Int *reducedWidth,
	Int *reducedHeight)
{
	if (width <= 0 ||
		height <= 0 ||
		divisor <= 0 ||
		reducedWidth == nullptr ||
		reducedHeight == nullptr) {
		return false;
	}

	*reducedWidth = (width + divisor - 1) / divisor;
	*reducedHeight = (height + divisor - 1) / divisor;
	return true;
}
