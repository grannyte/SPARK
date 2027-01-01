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

#ifndef H_SPK_IRRBUFFER
#define H_SPK_IRRBUFFER
#include <SPARK.h>
#include "Rendering/Irrlicht/SPK_IRR_DEF.h"
#include"IMeshBuffer.h"
namespace SPK
{
namespace IRR
{

	struct QuadVertice
	{
		//! Position
		irr::core::vector3df Pos;

		//! Normal vector
		irr::core::vector3df Normal;

		//! Texture coordinates
		irr::core::vector2d<irr::f32> TCoords;

		bool operator==(const QuadVertice &other) const
		{
			if ((this->Pos == other.Pos) && (this->Normal == other.Normal) && (this->TCoords == other.TCoords))
				return true;


			return false;
		}
	};


	struct PartiCleVertice
	{
		//! Position
		irr::core::vector3df Center;

		//! Normal vector
		irr::core::vector2df Scale;


		//! Color
		irr::video::SColor Color;

		//! Texture coordinates
		irr::core::vector2d<irr::f32> TCoords;

		bool operator==(const PartiCleVertice &other) const
		{
			if ((this->Center == other.Center) && (this->Scale == other.Scale) && (this->Color == other.Color) && (this->TCoords == other.TCoords))
				return true;


			return false;
		}
	};

	/**
	* @brief Gets a vertex layout of QuadVertice plus a per-instance record, built once per driver
	* @param driver : the driver
	* @param name : the name of the layout
	* @param addRecord : adds the attributes of the record, all in vertex buffer 1
	* @return the layout
	*/
	SPK_IRR_PREFIX irr::video::IVertexDescriptor* recordDescriptor(irr::video::IVideoDriver* driver,const char* name,void (*addRecord)(irr::video::IVertexDescriptor&));

	class SPK_IRR_PREFIX IRRBuffer : public RenderBuffer
	{
	public :

		/** @brief Constructor; descriptor NULL is the layout of QuadVertice plus PartiCleVertice */
		IRRBuffer(irr::IrrlichtDevice* device,size_t nbParticles,size_t nbVerticesPerParticle,size_t nbIndicesPerParticle,irr::video::IVertexDescriptor* descriptor = NULL);
		~IRRBuffer();

		irr::video::E_INDEX_TYPE getIndiceType() const;

		void positionAtStart();

		void setNextIndex(irr::u32 index);
		void setNextVertex(const Vector3D& vertex);
		void setVertex(const Vector3D& vertex, irr::u32 Pos);
		void setNextColor(const Color& color);
		void setColor(const Color& color, irr::u32 Pos);
		void skipNextColors(size_t nb);

		void setScale(float u, float v, irr::u32 Pos);
		void setNextScale(float u, float v);

		void setNextBaseTexCoords(float u, float v);
		void setBaseTexCoords(float u, float v, irr::u32 Pos);
		void setNextBasePosition(const Vector3D& vertex);
		void setBasePosition(const Vector3D& vertex, irr::u32 Pos);



		void setNextTexCoords(float u, float v);
		void setTexCoords(float u, float v, irr::u32 Pos);
		void skipNextTexCoords(size_t nb);

		irr::scene::CMeshBuffer<QuadVertice>& getMeshBuffer();
		const irr::scene::CMeshBuffer<QuadVertice>& getMeshBuffer() const;

		void setUsed(size_t nb);

	private :

		irr::scene::CMeshBuffer<QuadVertice>* meshBuffer;
		irr::scene::CVertexBuffer<QuadVertice>* vertexBuffer;
		irr::scene::CVertexBuffer<PartiCleVertice>* ParticleBuffer;
		irr::IrrlichtDevice* device;

		size_t nbParticles;
		size_t nbVerticesPerParticle;
		size_t nbIndicesPerParticle;

		size_t currentIndexIndex;
		size_t currentVertexIndex;
		size_t currentColorIndex;
		size_t currentTexCoordIndex;
		size_t currentScaleIndex;

		size_t currentBasePositionIndex;
		size_t currentBaseTexCoordIndex;
	};

	inline irr::video::E_INDEX_TYPE IRRBuffer::getIndiceType() const
	{
		return nbParticles * nbVerticesPerParticle > 65536 ? irr::video::EIT_32BIT : irr::video::EIT_16BIT;
	}

	inline void IRRBuffer::positionAtStart()
	{
		currentIndexIndex = 0;
		currentVertexIndex = 0;
		currentColorIndex = 0;
		currentTexCoordIndex = 0;
		currentScaleIndex = 0;
		currentBasePositionIndex = 0;
		currentBaseTexCoordIndex = 0;
	}

	inline void IRRBuffer::setNextIndex(irr::u32 index)
	{
		meshBuffer->getIndexBuffer()->setIndex(currentIndexIndex++,index);
	}

	inline void IRRBuffer::setNextVertex(const Vector3D& vertex)
	{
#ifndef NDEBUG
		Vector3D lvertex(vertex);
		if (vertex.getMax() > sqrt(FLT_MAX))
			lvertex.set(sqrt(FLT_MAX));
		((PartiCleVertice*)ParticleBuffer->getVertices())[currentVertexIndex++].Center.set(
			lvertex.x,
			lvertex.y,
			lvertex.z);
#else
		((PartiCleVertice*)ParticleBuffer->getVertices())[currentVertexIndex++].Center.set(
			vertex.x,
			vertex.y,
			vertex.z);
#endif
	}
	inline void IRRBuffer::setVertex(const Vector3D& vertex, irr::u32 Pos)
	{

#ifndef NDEBUG
		Vector3D lvertex(vertex);
		if (vertex.getMax() > sqrt(FLT_MAX))
			lvertex.set(sqrt(FLT_MAX));
		((PartiCleVertice*)ParticleBuffer->getVertices())[Pos].Center.set(
			lvertex.x,
			lvertex.y,
			lvertex.z);
#else
		((PartiCleVertice*)ParticleBuffer->getVertices())[Pos].Center.set(
			vertex.x,
			vertex.y,
			vertex.z);
#endif
	}

	inline void IRRBuffer::setScale(float u, float v, irr::u32 Pos)
	{
		((PartiCleVertice*)ParticleBuffer->getVertices())[Pos].Scale.set(
			u,
			v);
	}
	inline void IRRBuffer::setNextScale(float u, float v)
	{
		((PartiCleVertice*)ParticleBuffer->getVertices())[currentScaleIndex++].Scale.set(
			u,
			v);
	}
	inline void IRRBuffer::setNextColor(const Color& color)
	{
		((PartiCleVertice*)ParticleBuffer->getVertices())[currentColorIndex++].Color.set(color.getARGB());
	}

	inline void IRRBuffer::setColor(const Color& color, irr::u32 Pos)
	{
		((PartiCleVertice*)ParticleBuffer->getVertices())[Pos].Color.set(color.getARGB());
	}

	inline void IRRBuffer::skipNextColors(size_t nb)
	{
		currentColorIndex += nb;
	}

	inline void IRRBuffer::setNextBasePosition(const Vector3D& vertex)
	{
		((QuadVertice*)vertexBuffer->getVertices())[currentBasePositionIndex++].Pos.set(
			vertex.x,
			vertex.y,
			vertex.z);
	}
	inline void IRRBuffer::setBasePosition(const Vector3D& vertex, irr::u32 Pos)
	{
		((QuadVertice*)vertexBuffer->getVertices())[Pos].Pos.set(
			vertex.x,
			vertex.y,
			vertex.z);
	}

	inline void IRRBuffer::setNextBaseTexCoords(float u, float v)
	{
		((QuadVertice*)vertexBuffer->getVertices())[currentBaseTexCoordIndex++].TCoords.set(u, v);
	}
	inline void IRRBuffer::setBaseTexCoords(float u, float v, irr::u32 Pos)
	{
		((QuadVertice*)vertexBuffer->getVertices())[Pos].TCoords.set(u, v);
	}

	inline void IRRBuffer::setNextTexCoords(float u,float v)
	{
		((PartiCleVertice*)ParticleBuffer->getVertices())[currentTexCoordIndex++].TCoords.set(u, v);
	}
	inline void IRRBuffer::setTexCoords(float u, float v, irr::u32 Pos)
	{
		((PartiCleVertice*)ParticleBuffer->getVertices())[Pos].TCoords.set(u, v);
	}

	inline void IRRBuffer::skipNextTexCoords(size_t nb)
	{
		currentTexCoordIndex += nb;
	}

	inline irr::scene::CMeshBuffer<QuadVertice>& IRRBuffer::getMeshBuffer()
	{
		return *meshBuffer;
	}

	inline const irr::scene::CMeshBuffer<QuadVertice>& IRRBuffer::getMeshBuffer() const
	{
		return *meshBuffer;
	}
}}

#endif
