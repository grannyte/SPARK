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

#ifndef H_SPK_DOMAINFORCE
#define H_SPK_DOMAINFORCE

#include <vector>

namespace SPK
{
	/**
	* @brief Up to DisplacementField::MAX_DOMAINS regions, each with the gravity and the air a particle in it meets
	*
	* A particle belongs to one region only, chosen as a DisplacementField chooses : the first band holding it, otherwise the innermost sphere.<br>
	* Its user fills it, in the space particles are in, while no group updates. One table can serve any number of DomainForce : it is always shared.
	*/
	class SPK_PREFIX DomainForceTable : public SPKObject
	{
	public :

		struct Domain : public DomainRegion	// a sphere's axis is the one its air is flattened along
		{
			float strength = 0.0f;		/**< @brief gravity times squared distance, towards the origin */
			float coreRadius = 0.0f;	/**< @brief radius of the body that pulls, within which its pull fades to none at the origin ; 0 for no gravity */
			float airDensity = 0.0f;	/**< @brief density at airRadius ; 0 for no air */
			float airRadius = 0.0f;		/**< @brief radius of the surface the air lies on, its equator's when it is flattened */
			float polarRadius = 0.0f;	/**< @brief radius of that surface along the axis ; 0 for a sphere */
			float scaleHeight = 1.0f;	/**< @brief height over which the density falls e times */
			float airTop = 0.0f;		/**< @brief radius above which there is no air */
			float densityCap = 0.0f;	/**< @brief the density is never more than this */
			float tag = 0.0f;			/**< @brief a whole number that stays this domain's from one table to the next, 2 or more ; with 0 particles cross into it unchanged */
			Vector3D motion;			/**< @brief velocity of the domain's frame at its origin */
			Vector3D spin;				/**< @brief its angular velocity */
			Vector3D turn;				/**< @brief the rotation it has made since the last table, axis times angle ; the step after carries it out once */
		};

		static Ref<DomainForceTable> create();

		/**
		* @brief Replaces all domains
		* @param domains : the new ones
		* @param nb : their number ; those past DisplacementField::MAX_DOMAINS are left out
		* @param nbLeft : as many after them hold no particle any more, and only tell those that were in them how they moved ; the same limit
		*/
		void setDomains(const Domain* domains,size_t nb,size_t nbLeft = 0);

		/** @brief Gets all domains, those that hold no particle any more last */
		const std::vector<Domain>& getDomains() const { return domains; }

		/** @brief Gets how many domains hold particles */
		size_t getNbHolding() const { return nbHolding; }

		/** @brief Tells how often the domains were replaced, for copies of them kept elsewhere */
		unsigned int getRevision() const { return revision; }

	public :
		spark_description(DomainForceTable, SPKObject)
		(
		);

	private :

		std::vector<Domain> domains;
		size_t nbHolding;
		unsigned int revision;

		DomainForceTable();
		DomainForceTable(const DomainForceTable& table);
	};

	/**
	* @brief Pulls particles by the gravity of the domain they are in and slows them by its air
	*
	* Velocities are relative to the domain a particle is in : they turn with it, and change by the difference of the two motions where it crosses into another.<br>
	* Set the table once for every update of the system, or a turn is carried out twice ; with a constant or adaptive step it would be too.<br>
	* Mass plays no part. Without a table it does nothing. The table is not part of the description : it is set by who loads the effect.<br>
	* Both act at a particle's own position, in closed form over the step : drag never turns a velocity round, however long the step.
	*/
	class SPK_PREFIX DomainForce : public Modifier
	{
	public :

		/**
		* @brief Creates a new domain force
		* @param gravity : the share of the domain's gravity particles feel
		* @param drag : the rate air of density 1 slows particles at, per unit of time
		* @param lift : how air carries particles ; gravity is divided by 1 plus this times the density
		* @return a new domain force
		*/
		static Ref<DomainForce> create(float gravity = 1.0f,float drag = 0.0f,float lift = 0.0f);

		void setGravity(float gravity) { this->gravity = gravity; }
		float getGravity() const { return gravity; }

		/** @brief Sets the drag of air of density 1 @param drag : a rate per unit of time ; a negative one is taken as 0 */
		void setDrag(float drag) { this->drag = drag > 0.0f ? drag : 0.0f; }
		float getDrag() const { return drag; }

		/** @brief Sets how air carries particles @param lift : per unit of density ; a negative one is taken as 0 */
		void setLift(float lift) { this->lift = lift > 0.0f ? lift : 0.0f; }
		float getLift() const { return lift; }

		void setTable(const Ref<DomainForceTable>& table) { this->table = table; }
		const Ref<DomainForceTable>& getTable() const { return table; }

	public :
		spark_description(DomainForce, Modifier)
		(
			spk_attribute(float, gravity, setGravity, getGravity);
			spk_attribute(float, drag, setDrag, getDrag);
			spk_attribute(float, lift, setLift, getLift);
		);

	private :

		float gravity;
		float drag;
		float lift;
		Ref<DomainForceTable> table;

		// Data indices
		static const size_t NB_DATA = 1;
		static const size_t TAG_INDEX = 0;

		DomainForce(float gravity = 1.0f,float drag = 0.0f,float lift = 0.0f);
		DomainForce(const DomainForce& force);

		virtual void createData(DataSet& dataSet,const Group& group) const;
		virtual void init(Particle& particle,DataSet* dataSet) const;
		virtual void modify(Group& group,DataSet* dataSet,float deltaTime) const;
	};

	inline Ref<DomainForceTable> DomainForceTable::create()
	{
		return SPK_NEW(DomainForceTable);
	}

	inline Ref<DomainForce> DomainForce::create(float gravity,float drag,float lift)
	{
		return SPK_NEW(DomainForce,gravity,drag,lift);
	}
}

#endif
