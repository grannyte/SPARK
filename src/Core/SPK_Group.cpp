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

#include <algorithm> // for std::swap and std::sort
#include <limits> // for max float value

#include <SPARK_Core.h>
#include <ppl.h>
namespace SPK
{
	const float Group::DEFAULT_VALUES[NB_PARAMETERS] =
	{
		1.0f,	// PARAM_SCALE
		1.0f,	// PARAM_MASS
		0.0f,	// PARAM_ANGLE
		0.0f,	// PARAM_TEXTURE_INDEX
		0.0f,	// PARAM_ROTATION_SPEED
	};

	Group::Group(const Ref<System>& system,size_t capacity) :
		Transformable(SHARE_POLICY_FALSE),
		system(system.get()),
		nbEnabledParameters(0),
		minLifeTime(1.0f),
		maxLifeTime(1.0f),
		immortal(false),
		still(false),
		distanceComputationEnabled(false),
		sortingEnabled(false),
		AABBMin(),
		AABBMax(),
		graphicalRadius(1.0f),
		physicalRadius(1.0f),
		nbBufferedParticles(0),
		birthAction(),
		deathAction(),
		fieldKeys(NULL),
		fieldWarned(false),
		octree(NULL),
		gpuBackend(NULL),
		gpuResidencyMode(GPU_RESIDENCY_AUTO),
		gpuShadowReadback(true),
		gpuDirtyFromCpu(false),
		structureRevision(0),
		emitterRevision(0),
		nbEmitterGaps(0),
		framesSinceResidencySwitch(0)
	{
		reallocate(capacity);
	}

	Group::Group(const Group& group) :
		Transformable(group),
		system(NULL),
		nbEnabledParameters(0),
		minLifeTime(group.minLifeTime),
		maxLifeTime(group.maxLifeTime),
		immortal(group.immortal),
		still(group.still),
		distanceComputationEnabled(group.distanceComputationEnabled),
		sortingEnabled(group.sortingEnabled),
		AABBMin(group.AABBMin),
		AABBMax(group.AABBMax),
		graphicalRadius(group.graphicalRadius),
		physicalRadius(group.physicalRadius),
		nbBufferedParticles(0),
		fieldKeys(NULL),
		fieldWarned(false),
		octree(NULL),
		gpuBackend(NULL),
		gpuResidencyMode(group.gpuResidencyMode),
		gpuShadowReadback(group.gpuShadowReadback),
		gpuDirtyFromCpu(false),
		structureRevision(0),
		emitterRevision(0),
		nbEmitterGaps(0),
		framesSinceResidencySwitch(0)
	{
		reallocate(group.getCapacity());

		renderer.obj = group.copyChild(group.renderer.obj);
		renderer.dataSet = attachDataSet(renderer.obj.get());

		setColorInterpolator(group.copyChild(group.colorInterpolator.obj));
		for (size_t i = 0; i < NB_PARAMETERS; ++i)
			setParamInterpolator(static_cast<Param>(i),group.copyChild(group.paramInterpolators[i].obj));

		group.closeEmitterGaps();
		for (std::vector<Ref<Emitter> >::const_iterator it = group.emitters.begin(); it != group.emitters.end(); ++it)
			insertEmitter(group.copyChild(*it));

		for (std::vector<ModifierDef>::const_iterator it = group.modifiers.begin(); it != group.modifiers.end(); ++it)
		{
			const Ref<Modifier>& modifier = group.copyChild(it->obj);
			ModifierDef modifierDef(modifier,attachDataSet(modifier.get()));
			modifiers.push_back(modifierDef);
		}

		birthAction = group.copyChild(group.birthAction);
		deathAction = group.copyChild(group.deathAction);
		particleField = group.copyChild(group.particleField);
	}

	Group::~Group()
	{
		if (gpuBackend)
		{
			gpuBackend->onGroupDestroyed(*this);
			gpuBackend = NULL;
		}
		destroyAllAdditionnalData();

		SPK_DELETE_ARRAY(particleData.positions);
		SPK_DELETE_ARRAY(particleData.velocities);
		SPK_DELETE_ARRAY(particleData.oldPositions);
		SPK_DELETE_ARRAY(particleData.ages);
		SPK_DELETE_ARRAY(particleData.lifeTimes);
		SPK_DELETE_ARRAY(particleData.energies);
		SPK_DELETE_ARRAY(particleData.sqrDists);
		SPK_DELETE_ARRAY(particleData.colors);

		for (size_t i = 0; i < NB_PARAMETERS; ++i)
			SPK_DELETE_ARRAY(particleData.parameters[i]);

		SPK_DELETE(octree);

		emptyBufferedParticles();
	}

	Particle Group::getParticle(size_t index)
	{
		SPK_ASSERT(index < particleData.nbParticles,"Group::getParticle(size_t) - Particle index is out of bounds : " << index);
		// Non-const access may write: pull the GPU state first, then let the CPU arrays win until the next step.
		if (gpuBackend && !gpuDirtyFromCpu)
			syncFromGpu();
		markCpuWrite();
		return Particle(*this,index);
	}

	const Particle Group::getParticle(size_t index) const
	{
		SPK_ASSERT(index < particleData.nbParticles,"Group::getParticle(size_t) - Particle index is out of bounds : " << index);
		return Particle(const_cast<Group&>(*this),index);
	}

	void Group::setLifeTime(float minLifeTime,float maxLifeTime)
	{
		SPK_ASSERT(minLifeTime > 0.0f && maxLifeTime > 0.0f,"Group::setLifeTime(float,float) - Life times must not be set to negative values");
		if (minLifeTime <= maxLifeTime)
		{
			this->minLifeTime = minLifeTime;
			this->maxLifeTime = maxLifeTime;
		}
		else
		{
			SPK_LOG_WARNING("Group::setEnergy(float,float) - minEnergy is higher than maxEnergy - Values are swapped");
			this->minLifeTime = maxLifeTime;
			this->maxLifeTime = minLifeTime;
		}
	}

	bool Group::planBirths(float deltaTime)
	{
		closeEmitterGaps();
		struct Total
		{
			size_t emitters;
			unsigned int births;
			bool alive;
			void operator+=(const Total& other) { emitters += other.emitters; births += other.births; alive |= other.alive; }
		};

		const bool planned = renderer.obj && renderer.dataSet != NULL && renderer.obj->plansBirths();
		const size_t nbEmitters = emitters.size();
		emitterBirths.resize(nbEmitters);
		const Total total = forEachRangeCounted<Total>(nbEmitters,
			[&](size_t first,size_t last)
			{
				Total own = Total();
				for (size_t i = first; i < last; ++i)
				{
					Emitter& emitter = *emitters[i];
					const bool active = emitter.isActive();
					emitterBirths[i] = active ? static_cast<unsigned int>(emitter.updateTankFromTime(deltaTime)) : 0;
					own.emitters += emitterBirths[i] > 0;
					own.births += emitterBirths[i];
					own.alive |= active && emitter.getCurrentTank() != 0; // An emitter with some particles in its tank is still potentially alive
				}
				return own;
			},
			[&](const Total& all)
			{
				bearing.resize(planned ? 0 : all.emitters);
				firstBirth.resize(bearing.size() + 1);
				firstBirth[bearing.size()] = all.births;
			},
			[&](size_t first,size_t last,Total before)
			{
				if (!planned)
					for (size_t i = first; i < last; ++i)
						if (emitterBirths[i] > 0)
						{
							bearing[before.emitters] = emitters[i].get();
							firstBirth[before.emitters++] = before.births;
							before.births += emitterBirths[i];
						}
			});

		if (planned)
			renderer.obj->planBirths(deltaTime,renderer.dataSet,emitters,emitterBirths,emitterMarks,bearing,firstBirth);
		nbAutoBorn = firstBirth[bearing.size()];
		return total.alive;
	}

	bool Group::updateParticles(float deltaTime)
	{
		// A step only moves the field's clock; System fills the group once after all of them
		if (particleField)
		{
			particleField->advance(deltaTime);
			return particleField->isAlive();
		}

		// Prepares the additionnal data
		prepareAdditionnalData();

		nbManualBorn = nbBufferedParticles;
		const bool hasAliveEmitters = planBirths(deltaTime);
		size_t nbBorn = nbAutoBorn + nbManualBorn;

		if (gpuBackend)
		{
			GroupBirthPlan plan;
			plan.emitters = bearing.data();
			plan.firstBirth = firstBirth.data();
			plan.nbEmitters = bearing.size();
			plan.nbAutoBorn = nbAutoBorn;
			plan.nbManualBorn = nbManualBorn;

			bool gpuAlive = false;
			if (gpuBackend->update(*this,deltaTime,plan,gpuAlive))
			{
				emptyBufferedParticles();
				bearing.clear();
				removedWhileBearing.clear();
				return hasAliveEmitters || gpuAlive;
			}
			SPK_LOG_WARNING("Group::updateParticles(float) - GPU backend failed to step, falling back to the CPU path");
			setGpuBackend(NULL);
		}

		// Updates the position of particles function of their velocity
		if (isStill() != true)
		{
			//std::cout << "nbBorn : " << nbBorn << " still : " << still << std::endl;


			if (getNbParticles() > NB_PARTICLES_FOR_PARALLEL)
			{
				memcpy(particleData.oldPositions, particleData.positions, sizeof(Vector3D)*getNbParticles());
				Concurrency::parallel_for((size_t)0, getNbParticles(), [&](size_t i){
					// Updates the age of the particles function of the delta time
					particleData.ages[i] += deltaTime;
					particleData.positions[i] += particleData.velocities[i] * deltaTime;

					// Computes the energy of the particles (if they are not immortal)
					if (!immortal)
						particleData.energies[i] = 1.0f - particleData.ages[i] / particleData.lifeTimes[i];
				});
			}
			else
			{

				memcpy(particleData.oldPositions, particleData.positions, sizeof(Vector3D)*getNbParticles());
				for (size_t i = 0; i < getNbParticles(); ++i)
				{
					// Updates the age of the particles function of the delta time
					particleData.ages[i] += deltaTime;
					particleData.positions[i] += particleData.velocities[i] * deltaTime;
					// Computes the energy of the particles (if they are not immortal)
					if (!immortal)
						particleData.energies[i] = 1.0f - particleData.ages[i] / particleData.lifeTimes[i];
				}
			}

			interpolateParameters();

			// Updates the octree if one
			if (octree != NULL)
				octree->update();

			// Modifies the particles with specific active modifiers behavior
			for (std::vector<WeakModifierDef>::const_iterator it = activeModifiers.begin(); it != activeModifiers.end(); ++it)
				it->obj->modify(*this, it->dataSet, deltaTime);



			finishUpdate(nbBorn);
		}
		bearing.clear();
		removedWhileBearing.clear();
		return hasAliveEmitters || particleData.nbParticles > 0;
	}

	void Group::interpolateParameters()
	{
		if (colorInterpolator.obj)
			colorInterpolator.obj->interpolate(particleData.colors, *this, colorInterpolator.dataSet);
		for (size_t i = 0; i < nbEnabledParameters; ++i)
		{
			FloatInterpolatorDef& interpolator = paramInterpolators[enabledParamIndices[i]];
			interpolator.obj->interpolate(particleData.parameters[enabledParamIndices[i]], *this, interpolator.dataSet);
		}
	}

	bool Group::makeBirthsInParallel(size_t nbBorn,size_t& firstDead)
	{
		// An action may reach other groups, and a birth a modifier kills hands its place to the next one
		if (nbBorn - nbManualBorn < 2 * PARALLEL_RANGE || birthAction || deathAction || !initModifiers.empty() || particleField)
			return false;

		const size_t nbDead = forEachRangeCounted<size_t>(particleData.nbParticles,
			[&](size_t first,size_t last)
			{
				size_t nb = 0;
				for (size_t i = first; i < last; ++i)
					nb += particleData.energies[i] <= 0.0f;
				return nb;
			},
			[&](size_t nb) { deadParticles.resize(nb); },
			[&](size_t first,size_t last,size_t before)
			{
				for (size_t i = first; i < last; ++i)
					if (particleData.energies[i] <= 0.0f)
						deadParticles[before++] = static_cast<unsigned int>(i);
			});

		// The dead make room first, in their order, then the births go behind the living
		const size_t end = particleData.nbParticles;
		const size_t nbMade = std::min(nbBorn,nbDead + particleData.maxParticles - end);
		if (nbMade > nbDead)
			particleData.nbParticles += nbMade - nbDead;
		const auto placeOf = [&](size_t birth) { return birth < nbDead ? deadParticles[birth] : end + birth - nbDead; };

		size_t nbManual = nbManualBorn;
		BirthCursor none = {0,0};
		size_t made = 0;
		while (nbManual > 0 && made < nbMade)
			initParticle(placeOf(made++),none,nbManual);

		forEachRange(nbMade - made,[&](size_t,size_t first,size_t last)
		{
			size_t noManual = 0;
			BirthCursor next;
			next.birth = static_cast<unsigned int>(first);
			next.emitter = std::upper_bound(firstBirth.begin(),firstBirth.end(),next.birth) - firstBirth.begin() - 1;
			for (size_t i = first; i < last; ++i)
				initParticle(placeOf(made + i),next,noManual);
		});
		nbManualBorn = nbManual;
		firstDead = nbMade < nbDead ? deadParticles[nbMade] : particleData.nbParticles;
		return true;
	}

	void Group::finishUpdate(size_t nbBorn)
	{
		BirthCursor next = {0,0};
		size_t firstDead = 0;
		if (makeBirthsInParallel(nbBorn,firstDead))
			nbBorn = 0;

		// Checks dead particles and reinits or swaps
		for (size_t i = firstDead; i < getNbParticles(); ++i)
			if (particleData.energies[i] <= 0.0f)
			{
				// Death action
				if (deathAction && !particleField && deathAction->isActive())
				{
					Particle particle = getParticle(i); // fix for gcc
					deathAction->apply(particle);
				}

				bool replaceDeadParticle = false;
				while (!replaceDeadParticle && nbBorn > 0)
				{
					if (initParticle(i, next, nbManualBorn))
						replaceDeadParticle = true;
					--nbBorn;
				}

				if (!replaceDeadParticle)
				{
					swapParticles(i, particleData.nbParticles - 1);
					--particleData.nbParticles;
					--i; // As we need to test the swapped particle
				}
			}

		// Emits new particles if some left
		while (nbBorn > 0 && particleData.maxParticles - particleData.nbParticles > 0)
		{
			if (!initParticle(particleData.nbParticles++, next, nbManualBorn))
				--particleData.nbParticles;
			--nbBorn;
		}

		// Computes the distance of particles from the camera
		if (distanceComputationEnabled)
		{
			for (size_t i = 0; i < particleData.nbParticles; ++i)
				particleData.sqrDists[i] = getSqrDist(particleData.positions[i], system->getCameraPosition());
		}

		emptyBufferedParticles();



		if (renderer.renderBuffer == NULL && renderer.obj)
			renderer.renderBuffer = renderer.obj->attachRenderBuffer(*this);
		// Updates the renderer data
		if (renderer.obj && isStill() != true)
			renderer.obj->update(*this, renderer.dataSet);
	}

	void Group::renderParticles()
	{
		if (gpuBackend && renderer.obj && renderer.obj->isActive())
		{
			renderer.obj->prepareData(*this,renderer.dataSet);
			if (renderer.renderBuffer == NULL)
				renderer.renderBuffer = renderer.obj->attachRenderBuffer(*this);
			gpuBackend->render(*this);
			return;
		}
		renderParticlesFromCpuBuffer();
	}

	void Group::renderParticlesFromCpuBuffer()
	{
		if (renderer.obj && renderer.obj->isActive()&& particleData.nbParticles > 0)
		{

			renderer.obj->prepareData(*this,renderer.dataSet);
			if (renderer.renderBuffer == NULL)
				renderer.renderBuffer = renderer.obj->attachRenderBuffer(*this);
			renderer.obj->render(*this,renderer.dataSet,renderer.renderBuffer);
		}
	}

	void Group::updateRendererFromCpuData()
	{
		if (renderer.renderBuffer == NULL && renderer.obj)
			renderer.renderBuffer = renderer.obj->attachRenderBuffer(*this);
		if (renderer.obj)
			renderer.obj->update(*this,renderer.dataSet);
	}

	bool Group::setGpuBackend(IGroupGpuBackend* backend)
	{
		if (backend == gpuBackend)
			return true;

		if (gpuBackend)
		{
			gpuBackend->onDetach(*this);
			gpuBackend = NULL;
			gpuDirtyFromCpu = false;
			framesSinceResidencySwitch = 0;
		}

		if (backend)
		{
			if (particleField && !backend->fillsFields())
				return false;
			if (!backend->onAttach(*this))
				return false;
			gpuBackend = backend;
			gpuDirtyFromCpu = false;
			framesSinceResidencySwitch = 0;
		}
		return true;
	}

	GroupParticleView Group::acquireParticleView()
	{
		GroupParticleView view;
		view.nbParticles = particleData.nbParticles;
		view.capacity = particleData.maxParticles;
		view.positions = particleData.positions;
		view.velocities = particleData.velocities;
		view.oldPositions = particleData.oldPositions;
		view.ages = particleData.ages;
		view.energies = particleData.energies;
		view.lifeTimes = particleData.lifeTimes;
		view.sqrDists = particleData.sqrDists;
		view.colors = particleData.colors;
		for (size_t i = 0; i < NB_PARAMETERS; ++i)
			view.parameters[i] = particleData.parameters[i];
		return view;
	}

	void Group::syncFromGpu()
	{
		if (gpuBackend)
			gpuBackend->syncFromGpu(*this);
	}

	void Group::applyDisplacementField(const DisplacementField& field)
	{
		if (field.isIdentity())
			return;
		if (particleField)
			return; // each frame is already whole

		// Buffered positioned births (cross-group spawns) are in the space the field leaves; zone births are live.
		for (std::deque<CreationData>::iterator it = creationBuffer.begin(); it != creationBuffer.end(); ++it)
			if (!it->zone)
				it->position += field.evaluate(it->position);
		if (gpuBackend)
			gpuBackend->displacePendingBirths(*this,field);
		if (renderer.obj)
			renderer.obj->displace(field,renderer.dataSet);

		if (gpuBackend && !gpuDirtyFromCpu)
		{
			gpuBackend->applyDisplacementField(*this,field);
			return;
		}

		markCpuWrite();
		const size_t nb = getNbParticles();
		if (nb < 1000)
		{
			for (size_t i = 0; i < nb; ++i)
			{
				const Vector3D d = field.evaluate(particleData.positions[i]);
				particleData.oldPositions[i] += d;
				particleData.positions[i] += d;
			}
		}
		else
		{
			Concurrency::parallel_for(size_t(0),nb,[this,&field](size_t i)
			{
				const Vector3D d = field.evaluate(particleData.positions[i]);
				particleData.oldPositions[i] += d;
				particleData.positions[i] += d;
			});
		}
	}

	void Group::reallocate(size_t capacity)
	{
		SPK_ASSERT(capacity != 0,"Group::reallocate(size_t) - Group capacity must not be 0");

		if (isInitialized() && (!particleData.initialized || capacity != particleData.maxParticles))
		{
			// Shrinking below the live count: kill the excess first, else the next update overruns the new arrays/datasets.
			if (particleData.initialized && capacity < particleData.nbParticles)
			{
				const size_t oldNbParticles = particleData.nbParticles;
				if (deathAction && !particleField && deathAction->isActive())
					for (size_t i = capacity; i < oldNbParticles; ++i)
					{
						Particle particle = getParticle(i);
						deathAction->apply(particle);
					}
				particleData.nbParticles = capacity;
			}

			setGpuBackend(NULL);
			++structureRevision;
			destroyAllAdditionnalData();

			size_t copySize = particleData.nbParticles;
			if (capacity < copySize)
				copySize = capacity;

			reallocateArray(particleData.positions,capacity,copySize);
			reallocateArray(particleData.velocities,capacity,copySize);
			reallocateArray(particleData.oldPositions,capacity,copySize);
			reallocateArray(particleData.ages,capacity,copySize);
			reallocateArray(particleData.lifeTimes,capacity,copySize);
			reallocateArray(particleData.energies,capacity,copySize);
			reallocateArray(particleData.sqrDists,capacity,copySize);
			reallocateArray(particleData.colors,capacity,copySize);

			for (size_t i = 0; i < nbEnabledParameters; ++i)
				reallocateArray(particleData.parameters[enabledParamIndices[i]],capacity,copySize);

			particleData.initialized = true;
		}

		particleData.maxParticles = capacity;
	}

	void Group::setColorInterpolator(const Ref<ColorInterpolator>& interpolator)
	{
		if (colorInterpolator.obj != interpolator)
		{
			++structureRevision;
			detachDataSet(colorInterpolator.dataSet);
			colorInterpolator.obj = interpolator;
			colorInterpolator.dataSet = attachDataSet(interpolator.get());
		}
	}

	void Group::setParamInterpolator(Param param,const Ref<FloatInterpolator>& interpolator)
	{
		if (paramInterpolators[param].obj != interpolator)
		{
			++structureRevision;
			if (!paramInterpolators[param].obj && interpolator)
			{
				if (particleData.parameters[param] != NULL)
					SPK_LOG_FATAL("Group::setParamInterpolator(Param,FloatInterpolator*) - Unexpected memory leak happened");

				// Creates the data for the parameter
				if (isInitialized())
					particleData.parameters[param] = SPK_NEW_ARRAY(float,particleData.maxParticles);
			}
			else if (paramInterpolators[param].obj && !interpolator)
			{
				if (particleData.parameters[param] == NULL)
				{
					SPK_LOG_FATAL("Group::setParamInterpolator(Param,FloatInterpolator*) - Unexpected error happened");
				}

				// Destroys the data for the parameter
				SPK_DELETE_ARRAY(particleData.parameters[param]);
				particleData.parameters[param] = NULL;
			}

			detachDataSet(paramInterpolators[param].dataSet);

			paramInterpolators[param].obj = interpolator;
			paramInterpolators[param].dataSet = attachDataSet(interpolator.get());

			recomputeEnabledParamIndices();
		}
	}

	void Group::addEmitter(const Ref<Emitter>& emitter)
	{
		if (!emitter)
		{
			SPK_LOG_WARNING("Group::addEmitter(const Ref<Emitter>&) - A NULL emitter cannot be added to a group");
			return;
		}

		if (!insertEmitter(emitter))
		{
			SPK_LOG_WARNING("Group::addEmitter(const Ref<Emitter>&) - The emitter is already in the group and cannot be added");
			return;
		}
		++emitterRevision;
	}

	bool Group::insertEmitter(const Ref<Emitter>& emitter)
	{
		const unsigned int slot = freeEmitterSlots.empty() ? static_cast<unsigned int>(emitterPlaces.size()) : freeEmitterSlots.back();
		if (!emitterSlotOf.emplace(emitter.get(),slot).second)
			return false;
		if (freeEmitterSlots.empty())
			emitterPlaces.push_back(0);
		else
			freeEmitterSlots.pop_back();
		emitterPlaces[slot] = static_cast<unsigned int>(emitters.size());
		emitters.push_back(emitter);
		emitterSlots.push_back(slot);
		emitterMarks.push_back(0);
		return true;
	}

	void Group::closeEmitterGaps() const
	{
		if (nbEmitterGaps == 0)
			return;
		std::vector<Ref<Emitter> > closed;
		std::vector<unsigned int> slots,marks;
		forEachRangeCounted<size_t>(emitters.size(),
			[&](size_t first,size_t last)
			{
				size_t nb = 0;
				for (size_t i = first; i < last; ++i)
					nb += emitters[i].get() != NULL;
				return nb;
			},
			[&](size_t nb)
			{
				closed.resize(nb);
				slots.resize(nb);
				marks.resize(nb);
			},
			[&](size_t first,size_t last,size_t place)
			{
				for (size_t i = first; i < last; ++i)
					if (emitters[i])
					{
						closed[place] = emitters[i];
						emitters[i] = Ref<Emitter>();
						slots[place] = emitterSlots[i];
						marks[place] = emitterMarks[i];
						emitterPlaces[slots[place]] = static_cast<unsigned int>(place);
						++place;
					}
			});
		emitters.swap(closed);
		emitterSlots.swap(slots);
		emitterMarks.swap(marks);
		nbEmitterGaps = 0;
	}

	void Group::removeEmitter(const Ref<Emitter>& emitter)
	{
		const std::unordered_map<const Emitter*,unsigned int>::iterator found = emitterSlotOf.find(emitter.get());
		if (found != emitterSlotOf.end())
		{
			const unsigned int slot = found->second;
			emitterSlotOf.erase(found);
			freeEmitterSlots.push_back(slot);
			// Moved out first : the argument may be the one the list holds
			Ref<Emitter> removed;
			std::swap(removed,emitters[emitterPlaces[slot]]);
			++nbEmitterGaps;
			if (!bearing.empty()) // an action removed it in the middle of the births
				removedWhileBearing.push_back(removed);
			++emitterRevision;
		}
		else
			SPK_LOG_WARNING("Group::removeEmitter(const Ref<Emitter>&) - The emitter was not found in the group and cannot be removed");
	}

	void Group::addModifier(const Ref<Modifier>& modifier)
	{
		if (!modifier)
		{
			SPK_LOG_WARNING("Group::addModifier(const Ref<Modifier>&) - A NULL modifier cannot be added to a group");
			return;
		}

		for (std::vector<ModifierDef>::const_iterator it = modifiers.begin(); it != modifiers.end(); ++it)
			if (it->obj == modifier)
			{
				SPK_LOG_WARNING("Group::addModifier(const Ref<Modifier>&) - The modifier is already in the group and cannot be added");
				return;
			}

		ModifierDef modifierDef(modifier,attachDataSet(modifier.get()));
		modifiers.push_back(modifierDef);
		++structureRevision;
		if (isInitialized())
		{
			sortedModifiers.push_back(modifierDef);
			std::sort(sortedModifiers.begin(),sortedModifiers.end(),CompareModifierPriority());
			SPK_ASSERT(modifiers.size() == sortedModifiers.size(),"Group::addModifier(const Ref<Modifier>&) - Internal Error - Inconsistent storage of modifiers");
		}
	}

	void Group::removeModifier(const Ref<Modifier>& modifier)
	{
		for (std::vector<ModifierDef>::iterator it = modifiers.begin(); it != modifiers.end(); ++it)
		{
			if (it->obj == modifier)
			{
				++structureRevision;
				detachDataSet(it->dataSet);
				if (isInitialized())
					for (std::vector<WeakModifierDef>::iterator it2 = sortedModifiers.begin(); it2 != sortedModifiers.end(); ++it2)
						if (it2->obj == modifier)
						{
							sortedModifiers.erase(it2);
							break;
						}
				modifiers.erase(it);
				return;
			}
		}

		if (isInitialized() && modifiers.size() != sortedModifiers.size())
		{
			SPK_LOG_FATAL("Group::addModifier(Modifier*) - Internal Error - Inconsistent storage of modifiers");
		}
		else
		{
			SPK_LOG_WARNING("The modifier was not found in the group and cannot be removed");
		}
	}

	void Group::removeAllModifiers()
	{
		while(modifiers.size() > 0)
			removeModifier(modifiers.begin()->obj);
	}

	void Group::setRenderer(const Ref<Renderer>& renderer)
	{
		if (this->renderer.obj != renderer)
		{
			++structureRevision;
			destroyRenderBuffer();
			detachDataSet(this->renderer.dataSet);

			this->renderer.obj = renderer;
			this->renderer.dataSet = attachDataSet(renderer.get());
		}
	}

	void Group::recomputeEnabledParamIndices()
	{
		nbEnabledParameters = 0;
		for (size_t i = 0; i < NB_PARAMETERS; ++i)
			if (paramInterpolators[i].obj)
				enabledParamIndices[nbEnabledParameters++] = i;
	}

	void Group::initParameters(Particle& particle,RandomScope* random)
	{
		const size_t index = particle.getIndex();
		if (random != NULL)
			random->setModule(RandomScope::MODULE_COLOR);
		if (colorInterpolator.obj)
			colorInterpolator.obj->init(particleData.colors[index],particle,colorInterpolator.dataSet);
		else
			particleData.colors[index] = 0xFFFFFFFF;

		for (size_t i = 0; i < nbEnabledParameters; ++i)
		{
			if (random != NULL)
				random->setModule(RandomScope::MODULE_PARAM + static_cast<unsigned int>(enabledParamIndices[i]));
			FloatInterpolatorDef& interpolator = paramInterpolators[enabledParamIndices[i]];
			interpolator.obj->init(particleData.parameters[enabledParamIndices[i]][index],particle,interpolator.dataSet);
		}
	}

	bool Group::initParticle(size_t index,BirthCursor& next,size_t& nbManualBorn)
	{
		Particle particle(getParticle(index));

		particleData.ages[index] = 0.0f;
		particleData.energies[index] = 1.0f;
		particleData.lifeTimes[index] = SPK_RANDOM(minLifeTime,maxLifeTime);

		initParameters(particle);

		const size_t bornOf = nbManualBorn == 0 ? next.emitter : ~size_t(0);
		if (nbManualBorn == 0)
		{
			bearing[next.emitter]->emit(particle);
			if (++next.birth == firstBirth[next.emitter + 1])
				++next.emitter;
		}
		else
		{
			CreationData& creationData = creationBuffer.front();

			if (creationData.zone)
				creationData.zone->generatePosition(particle.position(),creationData.full,particle.getRadius());
			else
				particle.position() = creationData.position;

			if (creationData.emitter)
			{
				float speed = SPK_RANDOM(creationData.emitter->getForceMin(),creationData.emitter->getForceMax()) / particle.getParam(PARAM_MASS);
				creationData.emitter->generateVelocity(particle,speed);
			}
			else
				particle.velocity() = creationData.velocity;

			--creationBuffer.front().nb;
			--nbManualBorn;
			--nbBufferedParticles;
			if (creationBuffer.front().nb <= 0)
				creationBuffer.pop_front();
		}

		if (renderer.obj)
			renderer.obj->born(particle,bornOf,renderer.dataSet);

		particleData.oldPositions[index] = particleData.positions[index];

		for (std::vector<WeakModifierDef>::iterator it = initModifiers.begin(); it != initModifiers.end(); ++it)
			it->obj->init(particle,it->dataSet);

		if (particle.isAlive())
		{
			if (renderer.obj && renderer.obj->isActive())
				renderer.obj->init(particle,renderer.dataSet);

			// birth action
			if (birthAction && birthAction->isActive())
				birthAction->apply(particle);

			return true;
		}
		else
		{
			SPK_LOG_DEBUG("Particle " << index << " of Group " << this << " is born-dead");
			return false; // No birth neither death actions on born-dead particles
		}
	}

	void Group::swapParticles(size_t index0,size_t index1)
	{
		// Swaps particles attributes
		std::swap(particleData.positions[index0],particleData.positions[index1]);
		std::swap(particleData.velocities[index0],particleData.velocities[index1]);
		std::swap(particleData.oldPositions[index0],particleData.oldPositions[index1]);
		std::swap(particleData.ages[index0],particleData.ages[index1]);
		std::swap(particleData.energies[index0],particleData.energies[index1]);
		std::swap(particleData.lifeTimes[index0],particleData.lifeTimes[index1]);
		std::swap(particleData.sqrDists[index0],particleData.sqrDists[index1]);
		std::swap(particleData.colors[index0],particleData.colors[index1]);

		// Swaps particles enabled parameters
		for (size_t i = 0; i < nbEnabledParameters; ++i)
			std::swap(particleData.parameters[enabledParamIndices[i]][index0],particleData.parameters[enabledParamIndices[i]][index1]);

		// Swaps particles additionnal swappable data
		for (std::list<DataSet>::iterator it = dataSets.begin(); it != dataSets.end(); ++it)
			it->swap(index0,index1);
	}

	DataSet* Group::attachDataSet(DataHandler* dataHandler)
	{
		if (!isInitialized())
			return NULL;

		if (dataHandler != NULL && dataHandler->needsDataSet())
		{
			dataSets.push_back(DataSet());
			return &dataSets.back();
		}

		return NULL;
	}

	void Group::detachDataSet(DataSet* dataSet)
	{
		if (dataSet != NULL)
			for (std::list<DataSet>::iterator it = dataSets.begin(); it != dataSets.end(); ++it)
				if (&*it == dataSet)
				{
					dataSets.erase(it);
					break;
				}
	}

	void Group::destroyRenderBuffer()
	{
		SPK_DELETE(renderer.renderBuffer);
		renderer.renderBuffer = NULL;
	}

	void Group::destroyAllAdditionnalData()
	{
		destroyRenderBuffer();
		if (dataSets.size() > 0)
		for (std::list<DataSet>::iterator it = dataSets.begin(); it != dataSets.end(); ++it)
			it->destroyAllData();
	}

	void Group::manageOctreeInstance(bool needsOctree)
	{
		if (needsOctree && octree == NULL) // creates an octree if needed
			octree = SPK_NEW(Octree,this);
		else if (!needsOctree && octree != NULL) // deletes the octree if no more needed
		{
			SPK_DELETE(octree);
			octree = NULL;
		}
	}

	Octree* Group::getOctree()
	{
		if (gpuBackend)
			return NULL;

		bool needsOctree = false;
		for (std::vector<WeakModifierDef>::const_iterator it = sortedModifiers.begin(); it != sortedModifiers.end(); ++it)
			needsOctree |= it->obj->NEEDS_OCTREE;
		manageOctreeInstance(needsOctree);

		return octree;
	}

	void Group::sortParticles()
	{
		if (sortingEnabled && !gpuBackend)
			sortParticles(0,particleData.nbParticles - 1);
	}

	void Group::computeAABB()
	{
		if (((nbAutoBorn + nbManualBorn) > 0) || !still || particleField)
		{
			const float maxFloat = FLT_MAX;
			AABBMin.set(maxFloat, maxFloat, maxFloat);
			AABBMax.set(-maxFloat, -maxFloat, -maxFloat);

			if (gpuBackend && !gpuShadowReadback)
				gpuBackend->computeAABB(*this, AABBMin, AABBMax);
			else if (renderer.obj && renderer.obj->isActive())
			{
				renderer.obj->prepareData(*this, renderer.dataSet);
				renderer.obj->computeAABB(AABBMin, AABBMax, *this, renderer.dataSet);
			}
			else // Switches to default AABB computation
				for (size_t i = 0; i < particleData.nbParticles; ++i)
				{
					AABBMin.setMin(particleData.positions[i]);
					AABBMax.setMax(particleData.positions[i]);
				}
		}
	}

	void Group::sortParticles(int start,int end)
	{
		// quick sort implementation (can be optimized)
		if (start < end)
		{
			int i = start - 1;
			int j = end + 1;
			float pivot = particleData.sqrDists[(start + end) >> 1];
			while (true)
			{
				do ++i;
				while (particleData.sqrDists[i] > pivot);
				do --j;
				while (particleData.sqrDists[j] < pivot);
				if (i < j)
					swapParticles(i,j);
				else break;
			}

			sortParticles(start,j);
			sortParticles(j + 1,end);
		}
	}

	void Group::propagateUpdateTransform()
	{
		// One reference for the whole walk : a temporary per emitter makes every worker contend for the group's counter
		const Ref<Transformable> self(this);
		// An inactive emitter is skipped : its first update once active again recomputes its transform
		closeEmitterGaps();
		forEachRange(emitters.size(),[&](size_t,size_t first,size_t last)
		{
			for (size_t i = first; i < last; ++i)
				if (emitters[i]->isActive() && !emitters[i]->isShared())
					emitters[i]->updateTransform(self);
		});

		// A buffered manual birth may name an inactive emitter of this group
		for (auto& data : creationBuffer)
			if (data.emitter && !data.emitter->isActive() && !data.emitter->isShared()
				&& emitterSlotOf.count(data.emitter.get()) != 0)
				data.emitter->updateTransform(self);

		for(auto& it : modifiers)
			if (!it.obj->isShared() && it.obj->isLocalToSystem())
				it.obj->updateTransform(this);
	}

	void Group::addParticles(unsigned int nb,const Ref<Zone>& zone,const Ref<Emitter>& emitter,bool full)
	{
		SPK_ASSERT(emitter,"Group::addParticles(unsigned int,Zone*,Emitter*,bool) - emitter must not be NULL");
		SPK_ASSERT(zone,"Group::addParticles(unsigned int,Zone*,Emitter*,bool) - zone must not be NULL");
		addParticles(emitter->updateTankFromNb(nb),Vector3D(),Vector3D(),zone,emitter,full);
	}

	void Group::addParticles(unsigned int nb,const Ref<Zone>& zone,const Vector3D& velocity,bool full)
	{
		SPK_ASSERT(zone,"Group::addParticles(unsigned int,Zone*,const Vector3D&,bool) - zone must not be NULL");
		addParticles(nb,Vector3D(),velocity,zone,SPK_NULL_REF,full);
	}

	void Group::addParticles(unsigned int nb,const Vector3D& position,const Ref<Emitter>& emitter)
	{
		SPK_ASSERT(emitter,"Group::addParticles(unsigned int,const Vector3D&,Emitter*) - emitter must not be NULL");
		addParticles(emitter->updateTankFromNb(nb),position,Vector3D(),SPK_NULL_REF,emitter);
	}

	void Group::addParticles(unsigned int nb,const Ref<Emitter>& emitter)
	{
		SPK_ASSERT(emitter,"Group::addParticles(unsigned int,Emitter*) - emitter must not be NULL");
		addParticles(emitter->updateTankFromNb(nb),Vector3D(),Vector3D(),emitter->getZone(),emitter,emitter->isFullZone());
	}

	void Group::addParticles(const Ref<Zone>& zone,const Ref<Emitter>& emitter,float deltaTime,bool full)
	{
		SPK_ASSERT(emitter,"Group::addParticles(Zone*,Emitter*,float,bool) - emitter must not be NULL");
		SPK_ASSERT(zone,"Group::addParticles(Zone*,Emitter*,float,bool) - zone must not be NULL");
		addParticles(emitter->updateTankFromTime(deltaTime),Vector3D(),Vector3D(),zone,emitter,full);
	}

	void Group::addParticles(const Vector3D& position,const Ref<Emitter>& emitter,float deltaTime)
	{
		SPK_ASSERT(emitter,"Group::addParticles(const Vector3D&,Emitter*,float) - emitter must not be NULL");
		addParticles(emitter->updateTankFromTime(deltaTime),position,Vector3D(),SPK_NULL_REF,emitter);
	}

	void Group::addParticles(const Ref<Emitter>& emitter,float deltaTime)
	{
		SPK_ASSERT(emitter,"Group::addParticles(Emitter*,float) - emitter must not be NULL");
		addParticles(emitter->updateTankFromTime(deltaTime),Vector3D(),Vector3D(),emitter->getZone(),emitter,emitter->isFullZone());
	}

	float Group::addParticles(const Vector3D& start,const Vector3D& end,const Ref<Emitter>& emitter,float step,float offset)
	{
		SPK_ASSERT(emitter,"Group::addParticles(const Vector3D&,const Vector3D&,Emitter*,float,float) - emitter must not be NULL");

		if ((step <= 0.0f)||(offset < 0.0f))
			return 0.0f;

		Vector3D displacement = end - start;
		float totalDist = displacement.getNorm();

		while(offset < totalDist)
		{
			Vector3D position = start;
			position += displacement * offset / totalDist;
			addParticles(1,position,Vector3D(),Ref<Zone>(),emitter);
			offset += step;
		}

		return offset - totalDist;
	}

	float Group::addParticles(const Vector3D& start,const Vector3D& end,const Vector3D& velocity,float step,float offset)
	{
		if ((step <= 0.0f)||(offset < 0.0f))
			return 0.0f;

		Vector3D displacement = end - start;
		float totalDist = displacement.getNorm();

		while(offset < totalDist)
		{
			Vector3D position = start;
			position += displacement * (offset / totalDist);
			addParticles(1,position,velocity,Ref<Zone>(),Ref<Emitter>());
			offset += step;
		}

		return offset - totalDist;
	}

	void Group::addParticles(unsigned int nb,const Vector3D& position,const Vector3D& velocity,const Ref<Zone>& zone,const Ref<Emitter>& emitter,bool full)
	{
		if (nb == 0)
			return;

		SPK_ASSERT(isInitialized(),"Group::addParticles(unsigned int,const Vector3D&,const Vector3D&,Zone*,Emitter*,bool) - Particles cannot be added to an uninitialized group");

		CreationData data = {nb,position,velocity,zone,emitter,full};
		creationBuffer.push_back(data);
		nbBufferedParticles += nb;
	}

	void Group::flushBufferedParticles()
	{
		if (nbBufferedParticles == 0 || particleField) // a field's group drops them at its next frame
			return;

		prepareAdditionnalData();

		if (gpuBackend)
		{
			gpuBackend->pushManualBirths(*this);
			emptyBufferedParticles();
			return;
		}

		size_t nbManualBorn = nbBufferedParticles;

		BirthCursor none = {0,0};
		while (nbManualBorn > 0 && particleData.maxParticles - particleData.nbParticles > 0)
			if (!initParticle(particleData.nbParticles++,none,nbManualBorn))
				--particleData.nbParticles;

		emptyBufferedParticles();
	}

	void Group::emptyBufferedParticles()
	{
		creationBuffer.clear();
		nbBufferedParticles = 0;
	}

	inline void Group::prepareAdditionnalData()
	{
		if (renderer.obj)
			renderer.obj->prepareData(*this,renderer.dataSet);

		activeModifiers.clear();
		initModifiers.clear();

		bool needsOctree = false;
		for (std::vector<WeakModifierDef>::const_iterator it = sortedModifiers.begin(); it != sortedModifiers.end(); ++it)
		{
			it->obj->prepareData(*this,it->dataSet);	// if it has a data set, it is prepared
			if (it->obj->CALL_INIT)
				initModifiers.push_back(*it); // if its init method needs to be called it is added to the init vector
			if (it->obj->isActive())
				activeModifiers.push_back(*it); // if the modifier is active, it is added to the active vector
			needsOctree |= it->obj->NEEDS_OCTREE;
		}

		manageOctreeInstance(needsOctree);

		if (colorInterpolator.obj)
			colorInterpolator.obj->prepareData(*this,colorInterpolator.dataSet);

		for (size_t i = 0; i < nbEnabledParameters; ++i)
		{
			FloatInterpolatorDef& interpolator = paramInterpolators[enabledParamIndices[i]];
			interpolator.obj->prepareData(*this,interpolator.dataSet);
		}
	}

	void Group::initData()
	{
		if (isInitialized() && !particleData.initialized)
		{
			// Creates particle data arrays
			reallocate(particleData.maxParticles);

			// Creates data sets
			renderer.dataSet = attachDataSet(renderer.obj.get());
			colorInterpolator.dataSet = attachDataSet(colorInterpolator.obj.get());
			for (size_t i = 0; i < nbEnabledParameters; ++i)
			{
				FloatInterpolatorDef& interpolator = paramInterpolators[enabledParamIndices[i]];
				interpolator.dataSet = attachDataSet(interpolator.obj.get());
			}

			for (std::vector<ModifierDef>::iterator it = modifiers.begin(); it != modifiers.end(); ++it)
			{
				it->dataSet = attachDataSet(it->obj.get());
				sortedModifiers.push_back(*it);
			}
			std::sort(sortedModifiers.begin(),sortedModifiers.end(),CompareModifierPriority());
		}
	}

	void Group::setBirthAction(const Ref<Action>& action)
	{
		birthAction = action;
		++structureRevision;
	}

	void Group::setDeathAction(const Ref<Action>& action)
	{
		deathAction = action;
		++structureRevision;
	}

	bool Group::hasCrossGroupAction() const
	{
		return (birthAction && birthAction->writesOtherGroups())
			|| (deathAction && deathAction->writesOtherGroups());
	}

	DataSet* Group::getModifierDataSet(const Ref<Modifier>& modifier)
	{
		for (std::vector<ModifierDef>::const_iterator it = modifiers.begin(); it != modifiers.end(); ++it)
			if (it->obj == modifier)
				return it->dataSet;

		SPK_LOG_WARNING("Group::getModifierDataSet(Modifier*) - The modifier was not found in the group, NULL is returned");
		return NULL;
	}

	void Group::setGraphicalRadius(float radius)
	{
		if (radius < 0)
		{
			radius = 0.0f;
			SPK_LOG_WARNING("Group::setGraphicalRadius(float) - The radius cannot be set to a negative value - 0 is used");
		}
		graphicalRadius = radius;
	}

	void Group::setPhysicalRadius(float radius)
	{
		if (radius < 0)
		{
			radius = 0.0f;
			SPK_LOG_WARNING("Group::setPhysicalRadius(float) - The radius cannot be set to a negative value - 0 is used");
		}
		physicalRadius = radius;
	}

	Ref<SPKObject> Group::findByName(const std::string& name)
	{
		Ref<SPKObject> object = SPKObject::findByName(name);
		if (object) return object;

		if (renderer.obj)
		{
			object = renderer.obj->findByName(name);
			if (object) return object;
		}

		if (colorInterpolator.obj)
		{
			object = colorInterpolator.obj->findByName(name);
			if (object) return object;
		}

		for (size_t i = 0; i < NB_PARAMETERS; ++i)
			if (paramInterpolators[i].obj)
			{
				object = paramInterpolators[i].obj->findByName(name);
				if (object) return object;
			}

		closeEmitterGaps();
		for (std::vector<Ref<Emitter> >::const_iterator it = emitters.begin(); it != emitters.end(); ++it)
		{
			object = (*it)->findByName(name);
			if (object) return object;
		}

		for (std::vector<ModifierDef>::const_iterator it = modifiers.begin(); it != modifiers.end(); ++it)
		{
			object = it->obj->findByName(name);
			if (object) return object;
		}

		if (birthAction)
		{
			object = birthAction->findByName(name);
			if (object) return object;
		}

		if (deathAction)
		{
			object = deathAction->findByName(name);
			if (object) return object;
		}

		if (particleField)
		{
			object = particleField->findByName(name);
			if (object) return object;
		}

		return SPK_NULL_REF;
	}
}


bool SPK::System::isStill() const
{
	for (size_t i = 0; i < getNbGroups(); ++i)
	{
		if (!getGroup(i)->isStill())
			return false;
	}
	return true;
}