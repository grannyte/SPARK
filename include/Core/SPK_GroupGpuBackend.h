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

#ifndef H_SPK_GROUPGPUBACKEND
#define H_SPK_GROUPGPUBACKEND

#include <cstddef>
#include "Core/SPK_DEF.h"
#include "Core/SPK_Vector3D.h"
#include "Core/SPK_Color.h"
#include "Core/SPK_DisplacementField.h"
#include "Core/SPK_GpuSimulationSettings.h"

namespace SPK
{
	class Group;
	class Emitter;

	/** @brief Non-owning view of a Group's particle arrays, for a backend to pack and unpack */
	struct GroupParticleView
	{
		size_t nbParticles;
		size_t capacity;
		Vector3D* positions;
		Vector3D* velocities;
		Vector3D* oldPositions;
		float* ages;
		float* energies;
		float* lifeTimes;
		float* sqrDists;
		Color* colors;
		float* parameters[5];	/**< @brief NULL where the Param is disabled */
	};

	/** @brief Birth budget of one tick, already resolved by the CPU tank/flow accounting */
	struct GroupBirthPlan
	{
		const Emitter* const* emitters;	/**< @brief active emitters with a birth, in the order the CPU path would serve them */
		const unsigned int* firstBirth;	/**< @brief per active emitter the births of those before it, and their sum at the end */
		size_t nbEmitters;
		size_t nbAutoBorn;
		size_t nbManualBorn;
	};

	/**
	* @brief Interface a Group delegates its simulation to while GPU resident
	*
	* The backend is owned by whoever attached it (never by the Group) and must outlive the attachment.
	*/
	class SPK_PREFIX IGroupGpuBackend
	{
	public :

		virtual ~IGroupGpuBackend() {}

		/** @brief Uploads the group's current particles; false leaves the group on the CPU */
		virtual bool onAttach(Group& group) = 0;

		/** @brief Downloads and compacts the particles back into the group's arrays */
		virtual void onDetach(Group& group) = 0;

		/** @brief Called from the Group destructor while still attached; must not touch the group afterwards */
		virtual void onGroupDestroyed(Group& group) {}

		/**
		* @brief Runs one simulation step
		* @param alive : set to true if the group still holds live particles
		* @return false if the step could not run; the group then detaches and runs the CPU path this tick
		*/
		virtual bool update(Group& group, float deltaTime, const GroupBirthPlan& births, bool& alive) = 0;

		/** @brief Tells whether update() can make the particles of a group's ParticleField; a group with a field cannot attach to one that does not */
		virtual bool fillsFields() const { return false; }

		/** @brief Draws the group from GPU data */
		virtual void render(Group& group) = 0;

		/** @brief Conservative bound used when no CPU shadow of the particles exists */
		virtual void computeAABB(const Group& group, Vector3D& AABBMin, Vector3D& AABBMax) = 0;

		/** @brief Applies a displacement field to every live particle on the GPU */
		virtual void applyDisplacementField(Group& group, const DisplacementField& field) = 0;

		/** @brief Moves the positioned births the backend holds between steps (manual births, cross-group requests in flight) */
		virtual void displacePendingBirths(Group& group, const DisplacementField& field) {}

		/** @brief Queues the group's buffered manual births for the next step */
		virtual void pushManualBirths(Group& group) = 0;

		/** @brief Blocking download of the particles into the group's arrays; the group stays resident */
		virtual void syncFromGpu(Group& group) = 0;
	};
}

#endif
