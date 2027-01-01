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

#ifndef H_SPK_IRR_GPUFIELD
#define H_SPK_IRR_GPUFIELD

#include <functional>
#include <string>
#include "Rendering/Irrlicht/SPK_IRR_DEF.h"

namespace SPK
{
	class Group;

namespace IRR
{
	/** @brief How IRRGpuGroupBackend makes the particles of a field : one kernel, run once per frame after csFieldClear (SparkLattice.hlsl) */
	struct GpuFieldDesc
	{
		irr::s32 kernel;		/**< @brief a compute material bound like csLattice, its constants from IRRGpuGroupBackend::getCurrentTick */
		/**
		* @brief Uploads the frame and binds it, from t7 on; called with the field prepared
		*
		* Returns the thread groups to run, 0 for a frame without particles and -1 when it cannot be made, which sends the group to the CPU.
		*/
		std::function<irr::s32(irr::video::IVideoDriver*)> bind;

		GpuFieldDesc() : kernel(-1) {}
	};

	/** @brief Implemented by a ParticleField with a kernel of its own; one without it stays on the CPU */
	class IGpuField
	{
	public :

		virtual ~IGpuField() {}

		/**
		* @brief Describes the kernel
		* @param group : the group it fills
		* @param desc : filled in
		* @param reason : on failure, why the group has to stay on the CPU
		* @return whether the field can be made on the GPU
		*/
		virtual bool describeField(const Group& group, GpuFieldDesc& desc, std::string& reason) = 0;
	};
}}

#endif
