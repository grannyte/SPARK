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

#include <algorithm>
#include <limits>
#include <ppl.h>

#include <SPARK_Core.h>

namespace SPK
{
	void Group::setParticleField(const Ref<ParticleField>& field)
	{
		if (particleField == field)
			return;
		setGpuBackend(NULL);
		particleField = field;
		particleData.nbParticles = 0;
		fieldWarned = false;
		++structureRevision;
	}

	const std::uint64_t* Group::getParticleKeys() const
	{
		return fieldKeys != NULL && fieldKeys->isInitialized() ? SPK_GET_DATA(ArrayData<std::uint64_t>,fieldKeys,0).getData() : NULL;
	}

	bool Group::accelerateFromBirth(const Vector3D& acceleration)
	{
		if (!particleField || !particleField->hasBirths())
			return false;
		for (size_t i = 0; i < particleData.nbParticles; ++i)
		{
			const float age = particleData.ages[i];
			particleData.positions[i] += acceleration * (0.5f * age * age);
			particleData.velocities[i] += acceleration * age;
		}
		return true;
	}

	void Group::growForField(size_t nb)
	{
		setGpuBackend(NULL);
		particleData.nbParticles = 0;
		size_t capacity = particleData.maxParticles;
		while (capacity < nb)
			capacity *= 2;
		reallocate(capacity);
		prepareAdditionnalData();	// the larger arrays came without it
	}

	void Group::prepareParticleKeys()
	{
		if (fieldKeys == NULL)
		{
			dataSets.push_back(DataSet());
			fieldKeys = &dataSets.back();
		}
		if (!fieldKeys->isInitialized())
		{
			fieldKeys->init(1);
			fieldKeys->setData(0,SPK_NEW(ArrayData<std::uint64_t>,particleData.maxParticles,1));
			fieldKeys->setInitialized();
		}
	}

	void Group::fillFromField()
	{
		ParticleField& field = *particleField;
		prepareAdditionnalData();
		if (!field.isDrivenByOwner())
			field.prepare();
		// An owner may show one frame several times : its births and ends are told the first time only.
		const bool fresh = !field.isFrameEnded();
		const float span = static_cast<float>(field.getFrame().span);

		nbAutoBorn = nbManualBorn = 0;
		if (nbBufferedParticles > 0)
		{
			if (!fieldWarned)
				SPK_LOG_WARNING("Group::fillFromField() - Particles cannot be added to a group with a particle field - They are dropped");
			emptyBufferedParticles();
		}

		if (gpuBackend)
		{
			if (field.getBound() > particleData.maxParticles)
			{
				IGroupGpuBackend* const backend = gpuBackend;
				growForField(field.getBound());
				if (!setGpuBackend(backend))
					SPK_LOG_WARNING("Group::fillFromField() - GPU backend cannot be attached again after the group grew, falling back to the CPU path");
			}
			const GroupBirthPlan plan = {NULL,NULL,0,0,0};
			bool alive = false;
			if (gpuBackend && gpuBackend->update(*this,span,plan,alive))
			{
				field.endFrame();
				return;
			}
			if (gpuBackend)
			{
				SPK_LOG_WARNING("Group::fillFromField() - GPU backend failed to step, falling back to the CPU path");
				setGpuBackend(NULL);
			}
		}

		if (!field.isDrivenByOwner())
			field.find();
		const size_t nbLive = field.getNbParticles();
		const size_t nb = nbLive + field.getNbEnded();
		if (nb > particleData.maxParticles)
			growForField(nb);
		prepareParticleKeys();
		std::uint64_t* const keys = SPK_GET_DATA(ArrayData<std::uint64_t>,fieldKeys,0).getData();
		particleData.nbParticles = nb;
		if (nb > 0)
		{
			const FieldParticles particles = {particleData.positions,particleData.velocities,particleData.ages,particleData.lifeTimes,particleData.energies,keys};
			field.fill(particles);
		}

		const auto initOne = [this,keys](size_t i)
		{
			Particle particle(*this,i);
			RandomScope random(keys[i]);
			initParameters(particle,&random);
		};
		if (nb > NB_PARTICLES_FOR_PARALLEL)
			Concurrency::parallel_for(static_cast<size_t>(0),nb,initOne);
		else
			for (size_t i = 0; i < nb; ++i)
				initOne(i);
		interpolateParameters();

		// Until the modifiers ran, so that a particle they kill is not taken for one that ended.
		for (size_t i = nbLive; i < nb; ++i)
			particleData.energies[i] = std::numeric_limits<float>::min();

		if (octree != NULL)
			octree->update();
		for (std::vector<WeakModifierDef>::const_iterator it = activeModifiers.begin(); it != activeModifiers.end(); ++it)
			if (!it->obj->applyFromBirth(*this,it->dataSet) && !fieldWarned)
				SPK_LOG_WARNING("Group::fillFromField() - A " << it->obj->getClassName() << " set up like this only works step by step and is skipped on a particle field");
		fieldWarned = true;

		const bool rendered = renderer.obj && renderer.obj->isActive();
		const bool births = fresh && field.hasBirths() && birthAction && birthAction->isActive();
		const bool deaths = fresh && deathAction && deathAction->isActive();
		const auto finish = [&](size_t,size_t first,size_t last)
		{
			for (size_t i = first; i < last; ++i)
			{
				const float age = particleData.ages[i];
				particleData.oldPositions[i] = particleData.positions[i] - particleData.velocities[i] * std::min(span,age);
				if (particleData.energies[i] <= 0.0f)
					continue;
				Particle particle(*this,i);
				if (rendered && i < nbLive)
					renderer.obj->init(particle,renderer.dataSet);
				if (births && age < span)
					birthAction->apply(particle);
				if (deaths && i >= nbLive)
					deathAction->apply(particle);
			}
		};
		// An action may reach other groups
		if (births || deaths)
			finish(0,0,nb);
		else
			forEachRange(nb,finish);

		particleData.nbParticles = nbLive;
		finishUpdate(0);
		field.endFrame();
	}
}
