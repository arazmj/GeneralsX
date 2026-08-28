/*
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
*/

#pragma once

#include "Lib/BaseType.h"

class D3D9StateGuard
{
public:
	explicit D3D9StateGuard(void *device);
	~D3D9StateGuard();

	Bool isValid() const;
	Bool restore();

private:
	D3D9StateGuard(const D3D9StateGuard &);
	D3D9StateGuard &operator=(const D3D9StateGuard &);

	class Impl;
	Impl *m_impl;
};
