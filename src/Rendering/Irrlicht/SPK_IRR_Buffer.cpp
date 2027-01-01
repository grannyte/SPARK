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

#include <SPARK_Core.h>
#include "Rendering/Irrlicht/SPK_IRR_Buffer.h"
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace SPK
{
	namespace IRR
	{
		namespace
		{
			void addPointCloudRecord(irr::video::IVertexDescriptor& descriptor)
			{
				descriptor.addAttribute("Center", 3, irr::video::E_VERTEX_ATTRIBUTE_SEMANTIC::EVAS_TEXCOORD1, irr::video::EVAT_FLOAT, 1);
				descriptor.addAttribute("scale", 2, irr::video::E_VERTEX_ATTRIBUTE_SEMANTIC::EVAS_TEXCOORD2, irr::video::EVAT_FLOAT, 1);
				descriptor.addAttribute("inColor", 4, irr::video::E_VERTEX_ATTRIBUTE_SEMANTIC::EVAS_COLOR, irr::video::EVAT_UBYTE, 1);
				descriptor.addAttribute("inTexCoord1", 2, irr::video::E_VERTEX_ATTRIBUTE_SEMANTIC::EVAS_TEXCOORD3, irr::video::EVAT_FLOAT, 1);
			}
		}

		// One fully built descriptor per driver and name. Groups update on parallel workers, so the
		// build is serialised here; the driver's own reader/writer lock guards its descriptor table.
		irr::video::IVertexDescriptor* recordDescriptor(irr::video::IVideoDriver* driver, const char* name, void (*addRecord)(irr::video::IVertexDescriptor&))
		{
			static std::mutex section;
			static std::map<std::pair<irr::video::IVideoDriver*, std::string>, irr::video::IVertexDescriptor*> cache;
			std::lock_guard<std::mutex> guard(section);
			const std::pair<irr::video::IVideoDriver*, std::string> key(driver, name);
			irr::video::IVertexDescriptor* existing = driver->getVertexDescriptor(name);
			auto cached = cache.find(key);
			if (cached != cache.end() && cached->second == existing)
				return existing;
			if (!existing)
			{
				existing = driver->addVertexDescriptor(name);
				existing->addAttribute("inPosition", 3, irr::video::E_VERTEX_ATTRIBUTE_SEMANTIC::EVAS_POSITION, irr::video::EVAT_FLOAT, 0);
				existing->addAttribute("inNormal", 3, irr::video::E_VERTEX_ATTRIBUTE_SEMANTIC::EVAS_NORMAL, irr::video::EVAT_FLOAT, 0);
				existing->addAttribute("inTexCoord0", 2, irr::video::E_VERTEX_ATTRIBUTE_SEMANTIC::EVAS_TEXCOORD0, irr::video::EVAT_FLOAT, 0);
				addRecord(*existing);
				existing->setInstanceDataStepRate(irr::video::E_INSTANCE_DATA_STEP_RATE::EIDSR_PER_INSTANCE, 1, 1);
			}
			cache[key] = existing;
			return existing;
		}

		IRRBuffer::IRRBuffer(irr::IrrlichtDevice* device, size_t nbParticles, size_t nbVerticesPerParticle, size_t nbIndicesPerParticle, irr::video::IVertexDescriptor* descriptor) :
			RenderBuffer(),
			device(device),
			meshBuffer(NULL),
			nbParticles(nbParticles),
			nbVerticesPerParticle(nbVerticesPerParticle),
			nbIndicesPerParticle(nbIndicesPerParticle),
			currentIndexIndex(0),
			currentVertexIndex(0),
			currentColorIndex(0),
			currentTexCoordIndex(0)
		{
			SPK_ASSERT(nbParticles > 0, "IRRBuffer::IRRBuffer(irr::IrrlichtDevice*,irr::scene::E_PRIMITIVE_TYPE,size_t) - The number of particles cannot be 0");
			SPK_ASSERT(nbVerticesPerParticle > 0, "IRRBuffer::IRRBuffer(irr::IrrlichtDevice*,irr::scene::E_PRIMITIVE_TYPE,size_t) - The number of vertices per particle cannot be 0");
			SPK_ASSERT(nbIndicesPerParticle > 0, "IRRBuffer::IRRBuffer(irr::IrrlichtDevice*,irr::scene::E_PRIMITIVE_TYPE,size_t) - The number of indices per particle cannot be 0");

			irr::video::IVertexDescriptor* Psizedesc = descriptor ? descriptor : recordDescriptor(device->getVideoDriver(), "stdpcloud", addPointCloudRecord);
			meshBuffer = new irr::scene::CMeshBuffer<QuadVertice>(Psizedesc, getIndiceType());
			vertexBuffer = (irr::scene::CVertexBuffer<QuadVertice>*)meshBuffer->getVertexBuffer();
			ParticleBuffer = new irr::scene::CVertexBuffer<PartiCleVertice>();
			meshBuffer->addVertexBuffer(ParticleBuffer);
			// Allocates space for buffers
			setUsed(nbParticles);

			// TODO handle vbo
			meshBuffer->setHardwareMappingHint(irr::scene::EHM_STATIC, irr::scene::EBT_VERTEX_AND_INDEX, 0);
			meshBuffer->setHardwareMappingHint(irr::scene::EHM_DYNAMIC, irr::scene::EBT_VERTEX,1);
			meshBuffer->getVertexBuffer(0)->setHardwareMappingHint(irr::scene::EHM_STATIC);
		}

		IRRBuffer::~IRRBuffer()
		{
			meshBuffer->drop();
		}

		void IRRBuffer::setUsed(size_t nb)
		{
			if (nb > nbParticles) // Prevents the buffers from growing too much
			{
				SPK_LOG_WARNING("IRRBuffer::setUsed(nb) - The number of active particles cannot be more than the initial capacity. Value is clamped")
					nb = nbParticles;
			}
			if (vertexBuffer->getVertexCount() != nbVerticesPerParticle)
				vertexBuffer->set_used(nbVerticesPerParticle);
			if (ParticleBuffer->getVertexCount() != nb)
				ParticleBuffer->set_used(nb);
			if (meshBuffer->getIndexBuffer()->getIndexCount() != nbIndicesPerParticle)
				meshBuffer->getIndexBuffer()->set_used(nbIndicesPerParticle);

		}
	}
}
