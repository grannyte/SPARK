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
#include "Core/SPK_DomainRules.h"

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
		return DomainRules(&d).domainBandOffset(0u, DomainRules::toFloat3(r));
	}

	bool DisplacementField::isInBand(const Domain& d, const Vector3D& r)
	{
		return DomainRules(&d).domainBandHolds(0u, DomainRules::toFloat3(r));
	}

	Vector3D DisplacementField::evaluate(const Vector3D& particlePos) const
	{
		static_assert(MAX_DOMAINS == DOMAINS_MOST, "the shared rules walk over as many domains as a field holds");
		const Vector3D absPos = particlePos + previousOffset;
		const int holding = DomainRules(domains).domainHolding(DomainRules::toFloat3(absPos), static_cast<unsigned int>(nbDomains));
		const Domain* chosen = holding < 0 ? NULL : &domains[holding];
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
