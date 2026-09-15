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
	/**
	* @brief A uniform translation plus up to MAX_DOMAINS rigid corrections applied to every particle
	*
	* Data-only so the same field can be evaluated on the CPU or uploaded to a GPU kernel.
	* A particle inside several domains takes the innermost one (smallest radiusSq).
	*/
	struct SPK_PREFIX DisplacementField
	{
		static const size_t MAX_DOMAINS = 8;

		struct Domain
		{
			Vector3D origin;	/**< @brief domain centre in absolute space */
			float rigid[12];	/**< @brief 3x4 row-major rigid delta: rows [r00 r01 r02 tx] [r10 r11 r12 ty] [r20 r21 r22 tz] */
			float radiusSq;		/**< @brief squared domain radius */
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
		* @brief Computes the displacement to add to a particle at the given position
		* @param particlePos : the particle position in the group's current (offset) space
		* @return the displacement to add to the particle position and old position
		*/
		Vector3D evaluate(const Vector3D& particlePos) const;
	};
}

#endif
