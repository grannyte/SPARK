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

#ifndef H_SPK_LATTICEFIELD
#define H_SPK_LATTICEFIELD

#include <cmath>
#include <cstdint>
#include <vector>

#include "Core/SPK_ParticleField.h"

namespace SPK
{
	namespace LatticeLaw
	{
		typedef std::uint32_t uint;
		using std::floor;
		using std::sqrt;
#include "Extensions/Fields/SPK_LatticeLaw.hlsli"
	}

	/**
	* @brief An endless lattice of cells drifting past the eye, each holding its particles at places of its own
	*
	* For what is everywhere at once and has no source: dust, rain, snow, plankton. Only the cells round the eye are worked out, and the eye
	* finds the same particles wherever it comes back to.
	*/
	class SPK_PREFIX LatticeField : public ParticleField
	{
	public :

		/** @brief The most particles a cell can hold: a place in it has to fit 8 bits */
		static const unsigned int MAX_PER_CELL = 255;

		/**
		* @brief Creates a new lattice
		* @param cellSide : the width of a cell
		* @param perCell : how many particles a cell holds on average, at most MAX_PER_CELL
		* @param velocity : how the lattice drifts
		* @param reach : how far from the eye there are particles
		*/
		static Ref<LatticeField> create(float cellSide = 1.0f,float perCell = 1.0f,const Vector3D& velocity = Vector3D(),float reach = 10.0f);

		void setCellSide(float cellSide);
		float getCellSide() const;
		void setPerCell(float perCell);
		float getPerCell() const;

		/**
		* @brief Sets how the lattice drifts from the present clock on; what it drifted before stays
		* @param velocity : the velocity
		*/
		void setVelocity(const Vector3D& velocity);
		const Vector3D& getVelocity() const;
		void setReach(float reach);
		float getReach() const;

		virtual size_t getNbRanges() const;
		virtual void search(size_t range);
		virtual void gather();
		virtual size_t getBound() const;
		virtual size_t getNbParticles() const;
		virtual void fill(const FieldParticles& particles) const;

		/** @brief None: a particle of a lattice has always been there. Its age is the clock, its energy stays 1 */
		virtual bool hasBirths() const { return false; }

		/** @brief The prepared frame as a kernel reads it @return what is the same for all its boxes */
		const LatticeLaw::LatticeFrame& getLatticeFrame() const { return shown; }
		const std::vector<LatticeLaw::LatticeBox>& getLatticeBoxes() const { return boxes; }

	public :
		spark_description(LatticeField, ParticleField)
		(
			spk_attribute(float, cellSide, setCellSide, getCellSide);
			spk_attribute(float, perCell, setPerCell, getPerCell);
			spk_attribute(Vector3D, velocity, setVelocity, getVelocity);
			spk_attribute(float, reach, setReach, getReach);
		);

	protected :

		/** @brief One size of cell of one kind of particle */
		struct Layer
		{
			double side = 1.0;
			float perCell = 1.0f;
			double inner = 0.0;							/**< @brief from the eye, where its cells start and end */
			double outer = 10.0;
			unsigned int salt = 0;						/**< @brief tells its keys from other layers' */
			double drift[3] = { 0.0, 0.0, 0.0 };		/**< @brief how far it has drifted by the frame's clock */
			Vector3D velocity;
		};

		LatticeField(float cellSide = 1.0f,float perCell = 1.0f,const Vector3D& velocity = Vector3D(),float reach = 10.0f);
		LatticeField(const LatticeField& field);

		/**
		* @brief Lists the frame's layers; a field of several kinds gives one or more for each
		* @param layers : empty, receives them
		*/
		virtual void listLayers(std::vector<Layer>& layers) const;

		virtual void plan();

	private :

		/** @brief A cell in view that holds particles */
		struct Cell
		{
			size_t box;
			LatticeLaw::LatticeCell cell;
		};

		float cellSide;
		float perCell;
		Vector3D velocity;
		float reach;
		double drifted[3];				/**< @brief up to driftedAt, with earlier velocities */
		double driftedAt;

		std::vector<Layer> layers;
		std::vector<LatticeLaw::LatticeBox> boxes;
		size_t bound;
		LatticeLaw::LatticeFrame shown;
		std::vector<std::vector<Cell> > found;
		std::vector<size_t> starts;		/**< @brief each range's first particle, then their number */
	};

	inline Ref<LatticeField> LatticeField::create(float cellSide,float perCell,const Vector3D& velocity,float reach)
	{
		return SPK_NEW(LatticeField,cellSide,perCell,velocity,reach);
	}
}

#endif
