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
#include <algorithm>
#include "Core/SPK_DomainRules.h"
#include "Extensions/Modifiers/SPK_DomainForce.h"

namespace SPK
{
	namespace
	{
		using namespace HLSL;

		// The motion and the forces of SPK_DomainRules.hlsli over a table's domains.
		struct ForceRules : public DomainRules
		{
			const DomainForceTable::Domain* domains;

			explicit ForceRules(const DomainForceTable::Domain* domains) : DomainRules(domains), domains(domains) {}

			float domainStrength(uint i) const { return domains[i].strength; }
			float domainCoreRadius(uint i) const { return domains[i].coreRadius; }
			float domainAirDensity(uint i) const { return domains[i].airDensity; }
			float domainAirRadius(uint i) const { return domains[i].airRadius; }
			float domainPolarRadius(uint i) const { return domains[i].polarRadius; }
			float domainScaleHeight(uint i) const { return domains[i].scaleHeight; }
			float domainAirTop(uint i) const { return domains[i].airTop; }
			float domainDensityCap(uint i) const { return domains[i].densityCap; }
			float domainTag(uint i) const { return domains[i].tag; }
			float3 domainMotion(uint i) const { return toFloat3(domains[i].motion); }
			float3 domainSpin(uint i) const { return toFloat3(domains[i].spin); }
			float3 domainTurn(uint i) const { return toFloat3(domains[i].turn); }

#define DOMAIN_RULES_MOTION
#include "Core/SPK_DomainRules.hlsli"
#undef DOMAIN_RULES_MOTION
#define DOMAIN_RULES_FORCES
#include "Core/SPK_DomainRules.hlsli"
#undef DOMAIN_RULES_FORCES
		};
	}

	DomainForceTable::DomainForceTable() :
		SPKObject(SHARE_POLICY_TRUE),
		nbHolding(0),
		revision(0)
	{}

	DomainForceTable::DomainForceTable(const DomainForceTable& table) :
		SPKObject(table),
		domains(table.domains),
		nbHolding(table.nbHolding),
		revision(table.revision)
	{}

	void DomainForceTable::setDomains(const Domain* newDomains,size_t nb,size_t nbLeft)
	{
		const size_t most = DisplacementField::MAX_DOMAINS;
		nbHolding = nb < most ? nb : most;
		domains.assign(newDomains,newDomains + nbHolding);
		domains.insert(domains.end(),newDomains + nb,newDomains + nb + (nbLeft < most ? nbLeft : most));
		++revision;
	}

	DomainForce::DomainForce(float gravity,float drag,float lift) :
		Modifier(MODIFIER_PRIORITY_FORCE,true,true,false)
	{
		setGravity(gravity);
		setDrag(drag);
		setLift(lift);
	}

	DomainForce::DomainForce(const DomainForce& force) :
		Modifier(force),
		gravity(force.gravity),
		drag(force.drag),
		lift(force.lift),
		table(force.table)
	{}

	void DomainForce::createData(DataSet& dataSet,const Group& group) const
	{
		dataSet.init(NB_DATA);
		dataSet.setData(TAG_INDEX,SPK_NEW(FloatArrayData,group.getCapacity(),1));
		float* tags = SPK_GET_DATA(FloatArrayData,&dataSet,TAG_INDEX).getData();
		std::fill(tags,tags + group.getCapacity(),0.0f);
	}

	void DomainForce::init(Particle& particle,DataSet* dataSet) const
	{
		*SPK_GET_DATA(FloatArrayData,dataSet,TAG_INDEX).getParticleData(particle.getIndex()) = 0.0f;
	}

	void DomainForce::modify(Group& group,DataSet* dataSet,float deltaTime) const
	{
		if (!table || table->getDomains().empty())
			return;
		ForceRules rules(table->getDomains().data());
		const uint nbListed = static_cast<uint>(table->getDomains().size());
		const uint nbHolding = static_cast<uint>(table->getNbHolding());
		float* const tags = SPK_GET_DATA(FloatArrayData,dataSet,TAG_INDEX).getData();
		forEachRange(group.getNbParticles(),[&](size_t,size_t first,size_t last)
		{
			for (size_t i = first; i < last; ++i)
			{
				Particle particle = group.getParticle(i);
				const float3 p = DomainRules::toFloat3(particle.position());
				const int domain = rules.domainHolding(p,nbHolding);
				const ForceRules::DomainStep step = rules.domainFollowed(p,DomainRules::toFloat3(particle.velocity()),tags[i],domain,nbListed);
				tags[i] = step.tag;
				float3 v = step.velocity;
				if (domain >= 0)
				{
					const uint d = static_cast<uint>(domain);
					v = rules.domainVelocity(d,p - rules.domainOrigin(d),v,gravity,drag,lift,deltaTime);
				}
				particle.velocity().set(v.x,v.y,v.z);
			}
		});
	}
}
