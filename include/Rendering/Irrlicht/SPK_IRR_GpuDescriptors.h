//////////////////////////////////////////////////////////////////////////////////
// SPARK particle engine														//
// Copyright (C) 2008-2013														//
// Julien Fryer - julienfryer@gmail.com											//
// Thibault Lescoat - info-tibo <at> orange <dot> fr							//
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

#ifndef H_SPK_IRR_GPUDESCRIPTORS
#define H_SPK_IRR_GPUDESCRIPTORS

#include "Rendering/Irrlicht/SPK_IRR_DEF.h"

// Binary contract shared with SparkParticlesCommon.hlsli: keep both sides byte-identical.
// modData[particle].a/.b = dataSlot 0/1 (RandomForce); graph key y-bits are asuint(float) or ARGB by slot.

namespace SPK
{
	namespace IRR
	{
		/** @brief Emitter type codes written into GpuEmitterDesc.forceTypeZone.z */
		enum GpuEmitterType
		{
			GPU_EMITTER_STATIC = 0,
			GPU_EMITTER_STRAIGHT = 1,
			GPU_EMITTER_SPHERIC = 2,
			GPU_EMITTER_RANDOM = 3,
			GPU_EMITTER_NORMAL = 4,
		};

		/** @brief Zone type codes written into GpuZoneDesc.posType.w */
		enum GpuZoneType
		{
			GPU_ZONE_POINT = 0,
			GPU_ZONE_SPHERE = 1,
			GPU_ZONE_PLANE = 2,
			GPU_ZONE_BOX = 3,
			GPU_ZONE_CYLINDER = 4,
			GPU_ZONE_RING = 5,
		};

		/** @brief Modifier type codes written into GpuModifierDesc.typeZoneTest.x */
		enum GpuModifierType
		{
			GPU_MODIFIER_GRAVITY = 0,
			GPU_MODIFIER_FRICTION = 1,
			GPU_MODIFIER_LINEAR_FORCE = 2,
			GPU_MODIFIER_POINT_MASS = 3,
			GPU_MODIFIER_VORTEX = 4,
			GPU_MODIFIER_ROTATOR = 5,
			GPU_MODIFIER_OBSTACLE = 6,
			GPU_MODIFIER_DESTROYER = 7,
			GPU_MODIFIER_RANDOM_FORCE = 8,
			GPU_MODIFIER_COLLIDER = 9,
			GPU_MODIFIER_EMITTER_ATTACHER = 10,
		};

		/** @brief Emission kind codes written into GpuEmissionDesc.kindFlowNb.x */
		enum GpuEmissionKind
		{
			GPU_EMISSION_ATTACHER = 0,
			GPU_EMISSION_BIRTH_ACTION = 1,
			GPU_EMISSION_DEATH_ACTION = 2,
		};

		/** @brief GpuParticle.flags.w event bits, set by csUpdate/csBirth and cleared by csEmitRequests */
		enum GpuEmissionEvent
		{
			GPU_EVENT_DIED = 1,
			GPU_EVENT_BORN = 2,
		};

		/** @brief Interpolator kind codes written into GpuInterpolatorDesc.kindGraphAxis.x */
		enum GpuInterpolatorKind
		{
			GPU_INTERP_NONE = 0,
			GPU_INTERP_DEFAULT_INIT = 1,
			GPU_INTERP_RANDOM_INIT = 2,
			GPU_INTERP_SIMPLE = 3,
			GPU_INTERP_RANDOM = 4,
			GPU_INTERP_GRAPH = 5,
		};

		/** @brief Flags cbuffer bit indices, see SparkParticlesCommon.hlsli's SparkTick cbuffer */
		enum GpuTickFlag
		{
			GPU_FLAG_IMMORTAL = 1 << 0,
			GPU_FLAG_STILL = 1 << 1,
			GPU_FLAG_DISTANCE_COMPUTATION = 1 << 2,
			GPU_FLAG_HAS_INTERP_DATA = 1 << 3,
			GPU_FLAG_ATLAS_MODE = 1 << 4,
			GPU_FLAG_HAS_MODIFIER_DATA = 1 << 5,
		};

		/** @brief GpuParticle.velocityPrevCollide.w bits, see SparkCollide.hlsl */
		enum GpuCollideFlag
		{
			GPU_COLLIDE_ROLLBACK = 1,
			GPU_COLLIDE_PRE_KILLED = 2,
		};

		/** @brief Spatial hash grid dimensions shared with SparkCollide.hlsl */
		static const unsigned int GPU_GRID_CELLS = 65536;
		static const unsigned int GPU_GRID_BLOCKS = 256;

		/** @brief Mirrors HLSL GpuParticle (u0), 112 bytes */
		struct GpuParticle
		{
			float positionAge[4];
			float velocityLife[4];
			float oldPositionEnergy[4];
			float params[4];
			float rotSqrDistColorRng[4];
			float flags[4]; // x=alive(1/0), y=emitterIndex, z=emission flow accumulator, w=GpuEmissionEvent bits
			float velocityPrevCollide[4]; // xyz=velocity before the collision pass, w=GpuCollideFlag bits
		};
		static_assert(sizeof(GpuParticle) == 112, "GpuParticle layout mismatch");

		/** @brief Mirrors HLSL GpuInterpSlots (u1), 96 bytes */
		struct GpuInterpSlots
		{
			float slot[6][4];
		};
		static_assert(sizeof(GpuInterpSlots) == 96, "GpuInterpSlots layout mismatch");

		/** @brief Mirrors HLSL GpuModifierData (u2), 32 bytes */
		struct GpuModifierData
		{
			float a[4];
			float b[4];
		};
		static_assert(sizeof(GpuModifierData) == 32, "GpuModifierData layout mismatch");

		/** @brief Mirrors HLSL GpuEmitterDesc (t0), 96 bytes */
		struct GpuEmitterDesc
		{
			float posFull[4];
			float forceTypeZone[4];
			float axis0[4];
			float axis1[4];
			float axis2[4];
			float extra[4];
		};
		static_assert(sizeof(GpuEmitterDesc) == 96, "GpuEmitterDesc layout mismatch");

		/** @brief Mirrors HLSL GpuZoneDesc (t1), 80 bytes */
		struct GpuZoneDesc
		{
			float posType[4];
			float params[4];
			float axisX[4];
			float axisY[4];
			float axisZ[4];
		};
		static_assert(sizeof(GpuZoneDesc) == 80, "GpuZoneDesc layout mismatch");

		/** @brief Mirrors HLSL GpuModifierDesc (t2), 64 bytes */
		struct GpuModifierDesc
		{
			float typeZoneTest[4];
			float v0[4];
			float v1[4];
			float v2[4];
		};
		static_assert(sizeof(GpuModifierDesc) == 64, "GpuModifierDesc layout mismatch");

		/** @brief Mirrors HLSL GpuInterpolatorDesc (t3), 48 bytes; values/extra hold asuint()-encoded bit patterns */
		struct GpuInterpolatorDesc
		{
			unsigned int kindGraphAxis[4];
			unsigned int values[4];
			unsigned int extra[4];
		};
		static_assert(sizeof(GpuInterpolatorDesc) == 48, "GpuInterpolatorDesc layout mismatch");

		/** @brief Mirrors HLSL graphKeys entry (t4), 16 bytes; x = asuint(x), y0/y1 = asuint(float) or getARGB() */
		struct GpuGraphKey
		{
			unsigned int x;
			unsigned int y0;
			unsigned int y1;
			unsigned int pad;
		};
		static_assert(sizeof(GpuGraphKey) == 16, "GpuGraphKey layout mismatch");

		/** @brief Mirrors HLSL GpuBirthRequest (t8), 32 bytes; see encodeSourceTag/encodeBirthRequest for velTag.w */
		struct GpuBirthRequest
		{
			float posMass[4];
			float velTag[4];
		};
		static_assert(sizeof(GpuBirthRequest) == 32, "GpuBirthRequest layout mismatch");

		/** @brief Mirrors HLSL GpuEmissionDesc (t7, SparkBirthRequests.hlsl), 48 bytes: one EmitterAttacher or SpawnParticlesAction */
		struct GpuEmissionDesc
		{
			float kindFlowNb[4];		/**< @brief x=GpuEmissionKind, y=flow, z=minNb, w=maxNb */
			float emitterTank[4];		/**< @brief x=emitterIndex, y=tank (-1 infinite), z=zoneIndex, w=spare */
			float zoneLocalPos[4];		/**< @brief the base emitter zone's untransformed position */
		};
		static_assert(sizeof(GpuEmissionDesc) == 48, "GpuEmissionDesc layout mismatch");

		/** @brief Mirrors HLSL GpuBirthEmission (u1, SparkBirthRequests.hlsl), 32 bytes; posSlot.w = emission descriptor index */
		struct GpuBirthEmission
		{
			float posSlot[4];
			float velPad[4];
		};
		static_assert(sizeof(GpuBirthEmission) == 32, "GpuBirthEmission layout mismatch");

		/** @brief Mirrors HLSL GpuDomain (t6, SparkRecentre.hlsl), 128 bytes: one DisplacementField::Domain */
		struct GpuDomain
		{
			float originRadiusSq[4];
			float row0[4];
			float row1[4];
			float row2[4];
			float axisShape[4];		// xyz band axis, w shape
			float radialRadius[4];	// xyz band radial, w originRadius
			float bandEdges[4];		// innerOffset, outerOffset, lowHeight, highHeight
			float pad[4];
		};
		static_assert(sizeof(GpuDomain) == 128, "GpuDomain layout mismatch");

		/** @brief Mirrors HLSL sortKeys entry (u7, SparkSort.hlsl): x asuint(sqrDist), y instance index */
		struct GpuSortKey
		{
			unsigned int key;
			unsigned int index;
		};
		static_assert(sizeof(GpuSortKey) == 8, "GpuSortKey layout mismatch");

		/** @brief sourceTag value meaning literal posMass/velTag, no emitter/zone lookup */
		static const unsigned int GPU_BIRTH_SOURCE_LITERAL = 0xFFFFFFFFu;
		static const unsigned int GPU_BIRTH_NO_EMITTER = 0xFFFFu;
		static const unsigned int GPU_BIRTH_NO_ZONE = 0x7FFFu;
	}
}

#endif
