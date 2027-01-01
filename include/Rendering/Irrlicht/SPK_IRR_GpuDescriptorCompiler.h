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

#ifndef H_SPK_IRR_GPUDESCRIPTORCOMPILER
#define H_SPK_IRR_GPUDESCRIPTORCOMPILER

#include <string>
#include <unordered_map>
#include <vector>
#include "Rendering/Irrlicht/SPK_IRR_GpuDescriptors.h"

namespace SPK
{
	// Forward declarations only -- this header assumes the consumer includes <SPARK_Core.h> or
	// <SPARK.h> first (same convention as the other Rendering/Irrlicht headers in this fork),
	// which is where SPKObject/Zone/Emitter/Modifier/Action/Group/Vector3D/Color/Param/
	// ColorInterpolator/FloatInterpolator actually get defined.
	class SPKObject;
	class Zone;
	class Emitter;
	class Modifier;
	class Action;
	class Group;
	class EmitterAttacher;

	namespace IRR
	{
		/**
		* @class GpuDescriptorSet
		* @brief Compiles a SPARK Group's CPU objects (zones, emitters, modifiers, interpolators) into the flat GPU descriptor tables consumed by SparkParticles.hlsl
		*/
		class SPK_IRR_PREFIX GpuDescriptorSet
		{
		public :

			GpuDescriptorSet();

			/** @brief Resets all tables to empty */
			void clear();

			/** @brief Adds (deduping by pointer) a zone; NULL becomes a Point at the origin. @return its index in zones */
			unsigned int addZone(const Zone* zone);

			/** @brief Adds an emitter (and its zone, and a NormalEmitter's normal zone). @return its index in emitters */
			unsigned int addEmitter(const Emitter* emitter);

			/** @brief Makes the first places of emitters those of an update's bearing ones, for setBearing to fill. Before any addEmitter */
			void reserveBearing(size_t nb);

			/**
			* @brief Compiles the bearing emitters in parallel, each with a zone of its own. After everything else, so the indices a source tag packs stay small
			* @param bearing : as many as were reserved
			* @param points : per emitter of the last nbPoints, where its births take place instead of in its zone
			*/
			void setBearing(const Emitter* const* bearing, const std::vector<Vector3D>& points);

			/** @brief Adds a modifier at the given dataSlot (0 or 1, for stateful modifiers; ~0u = none). @return false if the modifier type is unsupported */
			bool addModifier(const Modifier* modifier, unsigned int dataSlot, const Group& group);

			/** @brief Sets the compiled color interpolator (interpolators[0]). @return false if unsupported; NULL clears it to kind None */
			bool setColorInterpolator(const ColorInterpolator* interp);

			/** @brief Sets the compiled interpolator for a float param (interpolators[1..5]). @return false if unsupported; NULL clears it to kind None */
			bool setParamInterpolator(Param p, const FloatInterpolator* interp);

			/** @brief Compiles an EmitterAttacher into emissions/emissionTargets. @return false if unsupported */
			bool addAttacher(const EmitterAttacher* attacher);

			/** @brief Compiles a birth action (a SpawnParticlesAction, or an ActionSet of them). @return false if unsupported */
			bool addBirthAction(const Action* action);

			/** @brief Compiles a death action (a SpawnParticlesAction, or an ActionSet of them). @return false if unsupported */
			bool addDeathAction(const Action* action);

			std::vector<GpuEmitterDesc> emitters;
			std::vector<GpuZoneDesc> zones;
			std::vector<GpuModifierDesc> modifiers;
			std::vector<GpuForceDomain> forceDomains;	/**< @brief the tables of the group's DomainForces, one after another */
			std::vector<GpuInterpolatorDesc> interpolators; // fixed 6: [0]=color, [1..5]=PARAM_SCALE..PARAM_ROTATION_SPEED
			std::vector<GpuGraphKey> graphKeys;
			std::vector<GpuEmissionDesc> emissions;
			std::vector<Group*> emissionTargets;	/**< @brief parallel to emissions; where the CPU delivers a read-back request */

			/** @brief Whether addBirthAction/addDeathAction have recorded a non-NULL, currently-unsupported action */
			bool hasUnsupportedActions;

			bool hasCollider;					/**< @brief whether collider below was filled in by addModifier */
			GpuModifierDesc collider;			/**< @brief the group's Collider: v0[0] = elasticity, zone-less */
			unsigned int nbPreCollisionModifiers;	/**< @brief modifiers[0..n) have a priority below MODIFIER_PRIORITY_COLLISION */
			float maxParamScale;				/**< @brief upper bound of PARAM_SCALE, for the collision grid cell size */

			static bool isSupportedEmitter(const Emitter* emitter);
			static bool isSupportedZone(const Zone* zone);
			static bool isSupportedModifier(const Modifier* modifier);

			/** @brief Whether an Action compiles: NULL, a SpawnParticlesAction, or an ActionSet of only those */
			static bool isSupportedAction(const Action* action);

			/** @brief Whether an EmitterAttacher compiles; reason is filled in on failure */
			static bool isSupportedAttacher(const EmitterAttacher* attacher, std::string& reason);

			/** @brief Accepts any Color or float Interpolator subtype this compiler can compile (DefaultInitializer/RandomInitializer/SimpleInterpolator/RandomInterpolator/GraphInterpolator of either) */
			static bool isSupportedInterpolator(const SPKObject* interp);

			/** @brief Packs a literal birth request (no emitter/zone lookup on the GPU); equivalent to sourceTag = GPU_BIRTH_SOURCE_LITERAL */
			static void encodeBirthRequest(GpuBirthRequest& out, const Vector3D& position, const Vector3D& velocity, float massHint);

			/** @brief Packs a birth request; sourceTag selects literal values or GPU-side re-derivation from a registered zone/emitter, see encodeSourceTag */
			static void encodeBirthRequest(GpuBirthRequest& out, const Vector3D& position, const Vector3D& velocity, float massHint, unsigned int sourceTag);

			/** @brief Encodes emitterIndex/zoneIndex/fullZone into the sourceTag bit layout consumed by csBirth phase B; pass ~0u for "none" */
			static unsigned int encodeSourceTag(unsigned int emitterIndex, unsigned int zoneIndex, bool full);

		private :

			// pointer -> already-assigned index, for addZone/addEmitter dedup
			std::unordered_map<const void*, unsigned int> zoneIndices;
			std::unordered_map<const void*, unsigned int> emitterIndices;

			size_t nbBearing;

			/** @brief Shared body of addBirthAction/addDeathAction; kind is a GpuEmissionKind */
			bool addAction(const Action* action, unsigned int kind);

			GpuZoneDesc makeZoneDesc(const Zone* zone) const;
			GpuEmitterDesc makeEmitterDesc(const Emitter* emitter, unsigned int zoneIndex, unsigned int normalZoneIndex) const;
			bool compileColorInterpolatorDesc(const ColorInterpolator* interp, GpuInterpolatorDesc& out);
			bool compileParamInterpolatorDesc(const FloatInterpolator* interp, Param p, GpuInterpolatorDesc& out);
		};
	}
}

#endif
