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

#ifndef H_SPK_IRR_GPUDRAW
#define H_SPK_IRR_GPUDRAW

#include <string>
#include "Rendering/Irrlicht/SPK_IRR_DEF.h"
#include "IMeshBuffer.h"

namespace SPK
{
	class Group;

namespace IRR
{
	/** @brief The records IRRGpuGroupBackend has a compaction kernel for; any other kind brings its own */
	enum GpuRecordKind
	{
		GPU_RECORD_QUAD = 0,
		GPU_RECORD_POINT = 1,
		GPU_RECORD_LINE = 2,
		GPU_RECORD_TRAIL = 3,
	};

	/** @brief How IRRGpuGroupBackend draws a group : one indirect list of fixed-size records. The defaults are IRRQuadRenderer's */
	struct GpuRecordDesc
	{
		unsigned int kind;					/**< @brief a GpuRecordKind, or any other value with a compactKernel */
		irr::s32 compactKernel;				/**< @brief -1 for the kind's own; else a compute material bound like csCompactQuad (SparkParticles.hlsl), its constants from IRRGpuGroupBackend::getCurrentTick */
		unsigned int stride;				/**< @brief bytes per record, a multiple of 4 */
		unsigned int recordsPerParticle;	/**< @brief at most; the instance buffer is sized with it */
		unsigned int indicesPerRecord;
		bool sortable;						/**< @brief the sort copies PartiCleVertice records, one per particle */
		bool drawable;						/**< @brief false simulates the group without drawing it */
		irr::scene::E_PRIMITIVE_TYPE primitive;

		GpuRecordDesc() :
			kind(GPU_RECORD_QUAD), compactKernel(-1), stride(32), recordsPerParticle(1), indicesPerRecord(6),
			sortable(true), drawable(true), primitive(irr::scene::EPT_TRIANGLES) {}
	};

	/** @brief Implemented by a renderer IRRGpuGroupBackend can draw; another backend asks its renderers in its own way */
	class IGpuRecordRenderer
	{
	public :

		virtual ~IGpuRecordRenderer() {}

		/**
		* @brief Describes the records of a group drawn by this renderer
		* @param group : the group
		* @param desc : filled in, holds the defaults on entry
		* @param reason : on failure, why the group has to stay on the CPU
		* @return whether the group can be drawn from the GPU
		*/
		virtual bool describeRecords(const Group& group, GpuRecordDesc& desc, std::string& reason) const = 0;
	};
}}

#endif
