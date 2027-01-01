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

#ifndef H_SPK_IRR_TRAILDATA
#define H_SPK_IRR_TRAILDATA

#include <vector>
#include <SPARK_Core.h>
#include "Rendering/Irrlicht/SPK_IRR_GpuDescriptors.h"

namespace SPK
{
namespace IRR
{
	/**
	* @class TrailData
	* @brief The trails of a group drawn by an IRRTrailRenderer : which emitter bears when, and which particle follows which
	*
	* The plan of the births is made here for both paths.<br>
	* On the CPU the links live here too ; a GpuGroupBackend keeps its own and hands them back when the group leaves it.
	*/
	class TrailData : public Data
	{
	public :

		static const size_t NO_BIRTH = ~size_t(0);

		explicit TrailData(size_t capacity);

		/**
		* @brief Decides the births of an update, at most one per emitter ; see Renderer::planBirths
		* @param marks : per emitter, its row + 1 ; good as long as the row still names the emitter
		* @param bearing : receives the emitters to bear, the stopped ones last
		*/
		void plan(float deltaTime,const std::vector<Ref<Emitter> >& emitters,const std::vector<unsigned int>& nbBorn,
			std::vector<unsigned int>& marks,std::vector<const Emitter*>& bearing,std::vector<unsigned int>& firstBirth);

		/** @brief Tells the particles were moved, for the trails of emitters that stop before the next update */
		void displace(const DisplacementField& field);

		/** @brief Takes every particle out of its trail ; the emitters begin anew with their next birth */
		void dropLinks();

		/** @brief Notes which birth of the plan a new particle is, NO_BIRTH for one of no emitter */
		void setBorn(Particle& particle,size_t birth);

		/** @brief Links the particles noted by setBorn */
		void linkBirths(Group& group);

		/**
		* @brief Gets the pieces of the trails
		* @param group : the group
		* @param maxPieceLength : see IRRTrailRenderer::setMaxPieceLength
		* @param records : receives the pieces, NULL if only the box is asked for
		* @param low : lowered to the box of the pieces, can be NULL
		* @param high : raised to it, can be NULL
		*/
		SPK_IRR_PREFIX void getPieces(const Group& group,float maxPieceLength,std::vector<GpuTrailRecord>* records,Vector3D* low,Vector3D* high) const;

		/**
		* @brief Takes over the links of a GPU group whose living particles have been packed
		* @param gpuLinks,gpuNext,gpuHeads : its buffers, one element per slot each
		* @param moved : the new slot + 1 of each old one, 0 for a dead particle
		*/
		void takeLinks(Group& group,const GpuTrailLink* gpuLinks,const unsigned int* gpuNext,const unsigned int* gpuHeads,const std::vector<unsigned int>& moved);

		size_t getFirstStopped() const { return firstStopped; }
		float getClock() const { return static_cast<float>(clock); }

		std::vector<GpuTrailRow> rows;
		std::vector<unsigned int> birthRows;	/**< @brief row + 1 of each birth of the plan */
		std::vector<GpuTrailLink> links;
		std::vector<unsigned int> nextOf;		/**< @brief slot + 1 of the particle born after this one, checked by the reader */
		std::vector<unsigned int> heads;		/**< @brief slot + 1 of a row's newest particle */
		bool linksMatch;						/**< @brief false once the group's particles were filled in without takeLinks */

	private :

		struct Look { unsigned int color; float scale; };

		// An emitter that emitted at the last update. The reference keeps its address from being reused while the row is held.
		struct Source
		{
			Ref<Emitter> emitter;
			unsigned int seen;
		};

		std::vector<unsigned int> born;			// per slot, 0 for not born at this update, 1 of no emitter, else its birth + 2
		std::vector<Look> looks;				// per row, how its newest particle looked at birth
		std::vector<Source> sources;			// parallel to rows
		std::vector<unsigned int> steps;		// per emitter, what trailSourceStep says of it at this update
		std::vector<unsigned int> freeRows;
		std::vector<unsigned int> stopped;		// rows to free at the next update, this one still reads them
		std::vector<DisplacementField> fields;	// applied since the rows' positions were read
		size_t firstStopped;
		unsigned int update;
		unsigned int nextUid;
		double clock;

		virtual void swap(size_t index0,size_t index1);
	};
}}

#endif
