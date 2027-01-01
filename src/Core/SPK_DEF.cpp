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

#include <atomic>
#include <ctime>

#include <SPARK.h>
#include "Extensions/Zones/SPK_Point.h" // for default zone

namespace SPK
{
	SPK_DEFINE_ENUM(Param, SPK_ENUM_PARAM)
		SPK_DEFINE_ENUM(Factor, SPK_ENUM_FACTOR)
		SPK_DEFINE_ENUM(InterpolationType, SPK_ENUM_INTERPOLATION_TYPE);
		SPK_DEFINE_ENUM(ConnectionStatus, SPK_ENUM_CONNECTION_STATUS);

	namespace
	{
		struct RandomState
		{
			unsigned int seed = 0;
			bool keyed = false;
			unsigned int key = 0;
			unsigned int draw = 0;		// the module in the high half
		};

		RandomState& getRandomState()
		{
			static thread_local RandomState state;
			if (state.seed == 0)
			{
				// The hash is one to one, so threads start apart; from 1 to 2^31 - 2, as the generator stays at 0.
				static std::atomic<unsigned int> nbThreads(0);
				state.seed = LatticeLaw::latticeHash(static_cast<unsigned int>(std::time(NULL)) + nbThreads++ * 0x9E3779B9u) % 2147483646u + 1u;
			}
			return state;
		}
	}

	double SPKContext::drawRandom()
	{
		RandomState& state = getRandomState();
		if (state.keyed)
		{
			SPK_ASSERT((state.draw + 1) % RandomScope::DRAWS_PER_MODULE != 0,"SPKContext::drawRandom() - A module drew so often for one particle that it reached the next one's numbers");
			return LatticeLaw::latticeUnit(LatticeLaw::latticeDraw(state.key,state.draw++));
		}
		// standard minimal
		state.seed = static_cast<unsigned int>(16807ull * state.seed % 2147483647ull);
		return (state.seed - 1) / 2147483646.0;
	}

	RandomScope::RandomScope(std::uint64_t key)
	{
		RandomState& state = getRandomState();
		keyed = state.keyed;
		this->key = state.key;
		draw = state.draw;
		state.keyed = true;
		state.key = LatticeLaw::latticeFold(static_cast<unsigned int>(key),static_cast<unsigned int>(key >> 32));
		state.draw = 0;
	}

	RandomScope::~RandomScope()
	{
		RandomState& state = getRandomState();
		state.keyed = keyed;
		state.key = key;
		state.draw = draw;
	}

	void RandomScope::setModule(unsigned int module)
	{
		getRandomState().draw = module * DRAWS_PER_MODULE;
	}

	SPKContext& SPKContext::get()
	{
		static SPKContext instance;
		return instance;
	}

	// This allows SPARK initialization at application start up
	SPKContext::SPKContext() :
		defaultZone()
	{
		// Ensure MemoryTracer is created before the context, because it will be used in the destructor
#ifdef SPK_TRACE_MEMORY
		SPK::SPKMemoryTracer::get();
#endif
	}

	// This allows SPARK finalization at application exit
	SPKContext::~SPKContext()
	{
		release();
	}

	void SPKContext::release()
	{
		// Default zone is destroyed
		defaultZone.reset();
	}

	const Ref<Zone>& SPKContext::getDefaultZone()
	{
		if (!defaultZone)
		{
			// Creates the zone by default
			defaultZone = Point::create();
			defaultZone->setShared(true);
		}
		return defaultZone;
	}
}
