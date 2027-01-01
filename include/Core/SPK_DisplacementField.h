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

#ifndef H_SPK_DISPLACEMENTFIELD
#define H_SPK_DISPLACEMENTFIELD

#include <cstddef>
#include "Core/SPK_DEF.h"
#include "Core/SPK_Vector3D.h"

namespace SPK
{
	/** @brief The region of a domain : a sphere, or an annulus of a disc */
	struct DomainRegion
	{
		Vector3D origin;	/**< @brief domain centre in absolute space; a band's reference point */
		float radiusSq = 0.0f;	/**< @brief squared domain radius (sphere) */
		int shape = 0;		/**< @brief a DisplacementField::Shape */
		Vector3D axis;				/**< @brief band: the disc's unit axis */
		Vector3D radial;			/**< @brief band: unit direction from the axis toward origin, normal to the axis */
		float originRadius = 0.0f;	/**< @brief band: distance of origin from the axis */
		float innerOffset = 0.0f;	/**< @brief band: inner edge radius minus originRadius */
		float outerOffset = 0.0f;	/**< @brief band: outer edge radius minus originRadius */
		float lowHeight = 0.0f;		/**< @brief band: lowest height along axis, from origin (exclusive) */
		float highHeight = 0.0f;	/**< @brief band: highest height along axis, from origin (exclusive) */
	};

	/**
	* @brief A uniform translation plus up to MAX_DOMAINS rigid corrections applied to every particle
	*
	* Data-only so the same field can be evaluated on the CPU or uploaded to a GPU kernel.
	* A particle inside a band takes the first band holding it; otherwise the innermost sphere (smallest radiusSq).
	*/
	struct SPK_PREFIX DisplacementField
	{
		static const size_t MAX_DOMAINS = 16;

		/** @brief The region a domain holds */
		enum Shape
		{
			SHAPE_SPHERE = 0,	/**< @brief within sqrt(radiusSq) of origin */
			SHAPE_BAND = 1,		/**< @brief an annulus of a disc: a radius range from its axis and a height range along it */
		};

		struct Domain : public DomainRegion
		{
			float rigid[12];	/**< @brief 3x4 row-major rigid delta: rows [r00 r01 r02 tx] [r10 r11 r12 ty] [r20 r21 r22 tz] */
		};

		Vector3D offset;			/**< @brief subtracted from every particle after the domain correction */
		Vector3D previousOffset;	/**< @brief added to a particle position to get its absolute position for the domain test */
		Domain domains[MAX_DOMAINS];
		size_t nbDomains;

		DisplacementField();

		/** @brief Sets a domain's rigid part to the identity */
		static void setIdentity(Domain& domain);

		/** @brief Tells whether evaluating this field would move nothing */
		bool isIdentity() const;

		/**
		* @brief Distance of a point from a band's axis, minus the band's originRadius
		* @param domain : a band domain
		* @param r : the point relative to the domain's origin
		* @return the difference; only origin-sized terms are rounded, whatever originRadius is
		*/
		static float bandRadialOffset(const Domain& domain, const Vector3D& r);

		/**
		* @brief Tells whether a point lies in a band domain: inner <= radius < outer, low < height < high
		* @param domain : a band domain
		* @param r : the point relative to the domain's origin
		* @return true inside the band
		*/
		static bool isInBand(const Domain& domain, const Vector3D& r);

		/**
		* @brief Computes the displacement to add to a particle at the given position
		* @param particlePos : the particle position in the group's current (offset) space
		* @return the displacement to add to the particle position and old position
		*/
		Vector3D evaluate(const Vector3D& particlePos) const;
	};
}

#endif
