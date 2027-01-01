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

#ifndef H_SPK_IRR_TRAILRENDERER
#define H_SPK_IRR_TRAILRENDERER

#include "Rendering/Irrlicht/SPK_IRR_Renderer.h"
#include "Rendering/Irrlicht/SPK_IRR_GpuDraw.h"
#include "Rendering/Irrlicht/SPK_IRR_TrailData.h"

namespace SPK
{
namespace IRR
{
	/**
	* @class IRRTrailRenderer
	* @brief A Renderer joining the particles each emitter bears one after the other into a ribbon
	*
	* The particles are ordinary ones : emitters bear them, modifiers move them. Only their drawing differs.<br>
	* While an emitter emits, the newest end of its ribbon stays on it. An emitter that stops ends its ribbon there; starting again begins another one.<br>
	* An emitter bears at most one particle per update in a group drawn this way, one when it starts and one when it stops.<br>
	* <br>
	* A ribbon's half width is the group's graphical radius times PARAM_SCALE times the emitter's birth size.<br>
	* The strength at each end is a float the shader is free to use as light (see Emitter::setBirthFactors).<br>
	* <br>
	* The group can live on the CPU or on the GPU : both follow the rules of SPK_IRR_TrailRules.hlsli, and the shader reads the same records.<br>
	* It has no shader of its own : material.MaterialType must be set to one reading GpuTrailRecord, else nothing is drawn.
	*/
	class SPK_IRR_PREFIX IRRTrailRenderer :	public IRRRenderer,
											public IGpuRecordRenderer
	{
	public :

		/**
		* @brief Creates and registers a new IRRTrailRenderer
		* @param d : the Irrlicht device
		* @param maxPieceLength : see setMaxPieceLength(float)
		* @param steps : the straight steps the curve between two particles is drawn in
		* @return A new registered IRRTrailRenderer
		*/
		static  Ref<IRRTrailRenderer> create(irr::IrrlichtDevice* d = NULL,float maxPieceLength = 0.0f,unsigned int steps = 8);

		/** @brief Sets the distance between two particles from which nothing is drawn between them, 0 for no limit */
		void setMaxPieceLength(float length);
		float getMaxPieceLength() const;

		/** @brief Gets the straight steps the curve between two particles is drawn in */
		unsigned int getSteps() const;

		/** @brief Gets the trails of a group drawn by an IRRTrailRenderer, NULL before its first update */
		static TrailData* getTrails(DataSet* dataSet);
		static const TrailData* getTrails(const DataSet* dataSet);

		virtual bool describeRecords(const Group& group,GpuRecordDesc& desc,std::string& reason) const;

		/** @brief Creates a buffer to draw records with that come from no group. @return the buffer, the caller's to delete */
		RenderBuffer* createRecordBuffer() const;

		/**
		* @brief Draws trail records with this renderer's material ; the world transform is the caller's
		* @param records : the records, read during the call only
		* @param nb : how many
		* @param buffer : one of createRecordBuffer, or of a group drawn by an IRRTrailRenderer
		*/
		void renderRecords(const GpuTrailRecord* records,size_t nb,RenderBuffer& buffer) const;

	public :
		spark_description(IRRTrailRenderer, IRRRenderer)
		(
			spk_attribute(float, maxPieceLength, setMaxPieceLength, getMaxPieceLength);
		);

	private :

		float maxPieceLength;
		unsigned int steps;

		IRRTrailRenderer(irr::IrrlichtDevice* d = NULL,float maxPieceLength = 0.0f,unsigned int steps = 8);
		IRRTrailRenderer(const IRRTrailRenderer& renderer);

		virtual RenderBuffer* attachRenderBuffer(const Group& group) const;

		virtual void createData(DataSet& dataSet,const Group& group) const;
		virtual bool plansBirths() const { return true; }
		virtual void planBirths(float deltaTime,DataSet* dataSet,const std::vector<Ref<Emitter> >& emitters,const std::vector<unsigned int>& nbBorn,
			std::vector<unsigned int>& marks,std::vector<const Emitter*>& bearing,std::vector<unsigned int>& firstBirth) const;
		virtual void born(Particle& particle,size_t emitterIndex,DataSet* dataSet) const;
		virtual void displace(const DisplacementField& field,DataSet* dataSet) const;
		virtual void update(Group& group,DataSet* dataSet) const;

		virtual void render(const Group& group,const DataSet* dataSet,RenderBuffer* renderBuffer) const;
		virtual void computeAABB(Vector3D& AABBMin,Vector3D& AABBMax,const Group& group,const DataSet* dataSet) const;
	};

	inline Ref<IRRTrailRenderer> IRRTrailRenderer::create(irr::IrrlichtDevice* d,float maxPieceLength,unsigned int steps)
	{
		return SPK_NEW(IRRTrailRenderer,d,maxPieceLength,steps);
	}

	inline void IRRTrailRenderer::setMaxPieceLength(float length)
	{
		maxPieceLength = length;
	}

	inline float IRRTrailRenderer::getMaxPieceLength() const
	{
		return maxPieceLength;
	}

	inline TrailData* IRRTrailRenderer::getTrails(DataSet* dataSet)
	{
		return dataSet && dataSet->isInitialized() ? static_cast<TrailData*>(dataSet->getData(0)) : NULL;
	}

	inline const TrailData* IRRTrailRenderer::getTrails(const DataSet* dataSet)
	{
		return getTrails(const_cast<DataSet*>(dataSet));
	}

	inline unsigned int IRRTrailRenderer::getSteps() const
	{
		return steps;
	}
}}

#endif
