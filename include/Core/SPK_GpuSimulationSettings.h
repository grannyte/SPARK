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

#ifndef H_SPK_GPUSIMULATIONSETTINGS
#define H_SPK_GPUSIMULATIONSETTINGS

#include <cstddef>
#include "Core/SPK_DEF.h"

namespace SPK
{
	/** @brief Per-group override of the process-wide GPU residency policy */
	enum GpuResidencyMode
	{
		GPU_RESIDENCY_AUTO = 0,			/**< @brief follow GpuSimulationSettings */
		GPU_RESIDENCY_FORCE_CPU = 1,	/**< @brief never simulate this group on the GPU */
		GPU_RESIDENCY_FORCE_GPU = 2,	/**< @brief simulate on the GPU whenever eligible, ignoring thresholds */
	};

	/**
	* @brief Process-wide GPU residency policy
	*
	* Plain statics: read every tick by the residency driver, written rarely (engine config, console).
	*/
	struct SPK_PREFIX GpuSimulationSettings
	{
		static bool enabled;						/**< @brief global kill switch, default false */
		static bool forceAll;						/**< @brief ignore capacity thresholds for every eligible group */
		static size_t upgradeCapacity;				/**< @brief a group at or above this capacity is upgraded */
		static size_t downgradeCapacity;			/**< @brief a resident group below this capacity is downgraded (hysteresis) */
		static unsigned int minFramesBetweenSwitches;	/**< @brief frame guard against residency flapping */
		static bool shadowReadbackEnabled;			/**< @brief mirror GPU particle data back into the CPU arrays every tick */
		static size_t shadowReadbackMaxCapacity;	/**< @brief above this capacity the shadow readback is skipped */
	};
}

#endif
