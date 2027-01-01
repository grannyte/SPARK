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

#ifndef H_SPK_DOMAINRULES
#define H_SPK_DOMAINRULES

#include "Core/SPK_DisplacementField.h"
#include "Core/SPK_ShaderTypes.h"

namespace SPK
{
	/** @brief SPK_DomainRules.hlsli's choice of a domain as C++, over an array of anything that starts as a DomainRegion ; for source files */
	struct DomainRules
	{
		typedef HLSL::uint uint;
		typedef HLSL::float3 float3;

		/** @brief Takes the domains @param domains : the first of them, which outlives this */
		template<typename D>
		explicit DomainRules(const D* domains) :
			first(reinterpret_cast<const char*>(static_cast<const DomainRegion*>(domains))),
			stride(sizeof(D))
		{}

		static float3 toFloat3(const Vector3D& v) { return float3(v.x,v.y,v.z); }
		static float sqrt(float a) { return std::sqrt(a); }

		const DomainRegion& region(uint i) const { return *reinterpret_cast<const DomainRegion*>(first + i * stride); }
		float3 domainOrigin(uint i) const { return toFloat3(region(i).origin); }
		float domainRadiusSq(uint i) const { return region(i).radiusSq; }
		bool domainIsBand(uint i) const { return region(i).shape == DisplacementField::SHAPE_BAND; }
		float3 domainAxis(uint i) const { return toFloat3(region(i).axis); }
		float3 domainRadial(uint i) const { return toFloat3(region(i).radial); }
		float domainOriginRadius(uint i) const { return region(i).originRadius; }
		float domainInner(uint i) const { return region(i).innerOffset; }
		float domainOuter(uint i) const { return region(i).outerOffset; }
		float domainLow(uint i) const { return region(i).lowHeight; }
		float domainHigh(uint i) const { return region(i).highHeight; }

#define DOMAIN_RULES_CHOICE
#include "Core/SPK_DomainRules.hlsli"
#undef DOMAIN_RULES_CHOICE

	private :

		const char* first;
		size_t stride;
	};
}

#endif
