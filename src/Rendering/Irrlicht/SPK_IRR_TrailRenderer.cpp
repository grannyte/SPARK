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

#include <SPARK_Core.h>
#include <cstring>
#include "Rendering/Irrlicht/SPK_IRR_TrailRenderer.h"
#include "Rendering/Irrlicht/SPK_IRR_GpuDescriptors.h"

namespace SPK
{
namespace IRR
{
	namespace
	{
		// The per-record half of the layout of GpuTrailRecord. The colours are read as .bgra, like every EVAT_UBYTE colour.
		void addTrailRecord(irr::video::IVertexDescriptor& descriptor)
		{
			descriptor.addAttribute("Older", 4, irr::video::EVAS_TEXCOORD1, irr::video::EVAT_FLOAT, 1);
			descriptor.addAttribute("Newer", 4, irr::video::EVAS_TEXCOORD2, irr::video::EVAT_FLOAT, 1);
			descriptor.addAttribute("OlderTangent", 4, irr::video::EVAS_TEXCOORD3, irr::video::EVAT_FLOAT, 1);
			descriptor.addAttribute("NewerTangent", 4, irr::video::EVAS_TEXCOORD4, irr::video::EVAT_FLOAT, 1);
			descriptor.addAttribute("WidthsFlagsSeed", 4, irr::video::EVAS_TEXCOORD5, irr::video::EVAT_FLOAT, 1);
			descriptor.addAttribute("Born", 2, irr::video::EVAS_TEXCOORD6, irr::video::EVAT_FLOAT, 1);
			descriptor.addAttribute("OlderColor", 4, irr::video::EVAS_TEXCOORD7, irr::video::EVAT_UBYTE, 1);
			descriptor.addAttribute("NewerColor", 4, irr::video::EVAS_TEXCOORD8, irr::video::EVAT_UBYTE, 1);
		}

		// The ribbon every record bends, with the records of a CPU group as its instances.
		class TrailBuffer : public IRRBuffer
		{
		public :

			struct Vertex : public GpuTrailRecord
			{
				bool operator==(const Vertex& other) const { return std::memcmp(this,&other,sizeof(Vertex)) == 0; }
			};

			TrailBuffer(irr::IrrlichtDevice* device,size_t nbVertices,size_t nbIndices) :
				IRRBuffer(device,1,nbVertices,nbIndices,recordDescriptor(device->getVideoDriver(),"spktrail",addTrailRecord)),
				records(new irr::scene::CVertexBuffer<Vertex>())
			{
				records->setHardwareMappingHint(irr::scene::EHM_DYNAMIC);
				getMeshBuffer().setVertexBuffer(records,1);
				records->drop();
			}

			irr::scene::CVertexBuffer<Vertex>* records;		// the mesh buffer's
			std::vector<GpuTrailRecord> pieces;
		};
	}

	IRRTrailRenderer::IRRTrailRenderer(irr::IrrlichtDevice* d,float maxPieceLength,unsigned int steps) :
		IRRRenderer(d,true),
		maxPieceLength(maxPieceLength),
		steps(steps < 1 ? 1 : steps)
	{}

	IRRTrailRenderer::IRRTrailRenderer(const IRRTrailRenderer& renderer) :
		IRRRenderer(renderer),
		maxPieceLength(renderer.maxPieceLength),
		steps(renderer.steps)
	{}

	bool IRRTrailRenderer::describeRecords(const Group&,GpuRecordDesc& desc,std::string&) const
	{
		desc.kind = GPU_RECORD_TRAIL;
		desc.stride = sizeof(GpuTrailRecord);
		desc.indicesPerRecord = (steps + 2) * 6;
		desc.sortable = false;
		desc.drawable = material.MaterialType != (irr::video::E_MATERIAL_TYPE)ShaderMaterialType.load();
		return true;
	}

	RenderBuffer* IRRTrailRenderer::attachRenderBuffer(const Group&) const
	{
		return createRecordBuffer();
	}

	RenderBuffer* IRRTrailRenderer::createRecordBuffer() const
	{
		const unsigned int rows = steps + 3;
		TrailBuffer* buffer = SPK_NEW(TrailBuffer,device,rows * 2,(steps + 2) * 6);
		buffer->positionAtStart();

		// x the side; y the place from the older end to the newer; z -1 or 1 on the row past an end, for a shader to round it
		for (unsigned int row = 0; row < rows; ++row)
		{
			const unsigned int step = row == 0 ? 0 : row - 1 > steps ? steps : row - 1;
			const float beyond = row == 0 ? -1.0f : row + 1 == rows ? 1.0f : 0.0f;
			for (int side = 0; side < 2; ++side)
			{
				buffer->setNextBasePosition(Vector3D(side == 0 ? -1.0f : 1.0f,(float)step / (float)steps,beyond));
				buffer->setNextBaseTexCoords(0.0f,0.0f);
			}
		}
		const unsigned int corners[6] = { 0, 1, 3, 0, 3, 2 };
		for (unsigned int row = 0; row + 1 < rows; ++row)
			for (int corner = 0; corner < 6; ++corner)
				buffer->setNextIndex(row * 2 + corners[corner]);

		buffer->getMeshBuffer().setDirty(irr::scene::EBT_VERTEX_AND_INDEX);
		return buffer;
	}

	void IRRTrailRenderer::createData(DataSet& dataSet,const Group& group) const
	{
		dataSet.init(1);
		dataSet.setData(0,SPK_NEW(TrailData,group.getCapacity()));
	}

	void IRRTrailRenderer::planBirths(float deltaTime,DataSet* dataSet,const std::vector<Ref<Emitter> >& emitters,const std::vector<unsigned int>& nbBorn,
		std::vector<unsigned int>& marks,std::vector<const Emitter*>& bearing,std::vector<unsigned int>& firstBirth) const
	{
		getTrails(dataSet)->plan(deltaTime,emitters,nbBorn,marks,bearing,firstBirth);
	}

	void IRRTrailRenderer::born(Particle& particle,size_t emitterIndex,DataSet* dataSet) const
	{
		if (TrailData* trails = getTrails(dataSet))
			trails->setBorn(particle,emitterIndex);
	}

	void IRRTrailRenderer::displace(const DisplacementField& field,DataSet* dataSet) const
	{
		if (TrailData* trails = getTrails(dataSet))
			trails->displace(field);
	}

	void IRRTrailRenderer::update(Group& group,DataSet* dataSet) const
	{
		if (TrailData* trails = getTrails(dataSet))
			trails->linkBirths(group);
	}

	void IRRTrailRenderer::render(const Group& group,const DataSet* dataSet,RenderBuffer* renderBuffer) const
	{
		const TrailData* trails = getTrails(dataSet);
		if (!trails || material.MaterialType == (irr::video::E_MATERIAL_TYPE)ShaderMaterialType.load())
			return;
		TrailBuffer& buffer = static_cast<TrailBuffer&>(*renderBuffer);
		trails->getPieces(group,maxPieceLength,&buffer.pieces,NULL,NULL);
		renderRecords(buffer.pieces.data(),buffer.pieces.size(),buffer);
	}

	void IRRTrailRenderer::renderRecords(const GpuTrailRecord* records,size_t nb,RenderBuffer& renderBuffer) const
	{
		if (nb == 0 || material.MaterialType == (irr::video::E_MATERIAL_TYPE)ShaderMaterialType.load())
			return;
		TrailBuffer& buffer = static_cast<TrailBuffer&>(renderBuffer);
		buffer.records->set_used((irr::u32)nb);
		std::memcpy(buffer.records->getVertices(),records,nb * sizeof(GpuTrailRecord));
		buffer.records->setDirty();
		irr::video::IVideoDriver* driver = device->getVideoDriver();
		driver->setMaterial(material);
		driver->drawMeshBuffer(&buffer.getMeshBuffer());
	}

	void IRRTrailRenderer::computeAABB(Vector3D& AABBMin,Vector3D& AABBMax,const Group& group,const DataSet* dataSet) const
	{
		for (ConstGroupIterator particleIt(group); !particleIt.end(); ++particleIt)
		{
			AABBMin.setMin(particleIt->position());
			AABBMax.setMax(particleIt->position());
		}
		if (const TrailData* trails = getTrails(dataSet))
			trails->getPieces(group,maxPieceLength,NULL,&AABBMin,&AABBMax);
	}
}}
