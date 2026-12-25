//////////////////////////////////////////////////////////////////////////////////
// SPARK particle engine														//
// Copyright (C) 2008-2013 - Julien Fryer - julienfryer@gmail.com				//
//																				//
// This software is provided 'as-is', without any express or implied			//
// warranty.  In no event will the authors be held liable for any damages		//
// arising from the use of this software.										//
//																				//
// Permission is granted to anyone to use this software for any purpose,		//
// including commercial applications, and to alter it and redistribute it		//
// freely, subject to the following restrictions:								//
//																				//
// 1. The origin of this software must not be misrepresented; you must not		//
//    claim that you wrote the original software. If you use this software		//
//    in a product, an acknowledgment in the product documentation would be		//
//    appreciated but is not required.											//
// 2. Altered source versions must be plainly marked as such, and must not be	//
//    misrepresented as being the original software.							//
// 3. This notice may not be removed or altered from any source distribution.	//
//////////////////////////////////////////////////////////////////////////////////

#include <SPARK_Core.h>

namespace SPK
{
	DisplacementField::DisplacementField() :
		offset(),
		previousOffset(),
		nbDomains(0)
	{
		for (size_t i = 0; i < MAX_DOMAINS; ++i)
		{
			setIdentity(domains[i]);
			domains[i].origin.set(0.0f, 0.0f, 0.0f);
			domains[i].radiusSq = 0.0f;
		}
	}

	void DisplacementField::setIdentity(Domain& domain)
	{
		for (size_t i = 0; i < 12; ++i)
			domain.rigid[i] = 0.0f;
		domain.rigid[0] = domain.rigid[5] = domain.rigid[10] = 1.0f;
	}

	bool DisplacementField::isIdentity() const
	{
		return offset.getSqrNorm() < 0.0001f && nbDomains == 0;
	}

	float DisplacementField::bandRadialOffset(const Domain& d, const Vector3D& r)
	{
		const float y = dotProduct(r, d.axis);
		const float x = dotProduct(r, d.radial);
		const Vector3D w = r - d.axis * y - d.radial * x;
		const float w2 = w.getSqrNorm();
		const float s = d.originRadius + x;
		// sqrt(s*s + w2) - originRadius, without the difference of two axis-sized terms when s > 0
		return s > 0.0f ? x + w2 / (s + std::sqrt(s * s + w2)) : std::sqrt(s * s + w2) - d.originRadius;
	}

	bool DisplacementField::isInBand(const Domain& d, const Vector3D& r)
	{
		const float y = dotProduct(r, d.axis);
		if (!(y > d.lowHeight && y < d.highHeight)) return false;
		const float radial = bandRadialOffset(d, r);
		return radial >= d.innerOffset && radial < d.outerOffset;
	}

	Vector3D DisplacementField::evaluate(const Vector3D& particlePos) const
	{
		const Vector3D absPos = particlePos + previousOffset;
		const Domain* chosen = NULL;
		float bestRadiusSq = -1.0f;
		for (size_t i = 0; i < nbDomains && i < MAX_DOMAINS; ++i)
		{
			const Domain& d = domains[i];
			const Vector3D r = absPos - d.origin;
			if (d.shape == SHAPE_BAND)
			{
				if (!isInBand(d, r)) continue;
				chosen = &d;
				break;
			}
			if (r.getSqrNorm() > d.radiusSq) continue;
			if (bestRadiusSq >= 0.0f && d.radiusSq >= bestRadiusSq) continue;
			bestRadiusSq = d.radiusSq;
			chosen = &d;
		}
		Vector3D carrierDisplacement;
		if (chosen)
		{
			const float* m = chosen->rigid;
			carrierDisplacement.set(
				m[0] * absPos.x + m[1] * absPos.y + m[2] * absPos.z + m[3] - absPos.x,
				m[4] * absPos.x + m[5] * absPos.y + m[6] * absPos.z + m[7] - absPos.y,
				m[8] * absPos.x + m[9] * absPos.y + m[10] * absPos.z + m[11] - absPos.z);
		}
		return carrierDisplacement - offset;
	}
}
