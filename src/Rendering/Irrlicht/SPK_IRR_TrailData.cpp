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
#include <cmath>
#include <cstring>
#include <ppl.h>
#include "Core/SPK_ShaderTypes.h"
#include "Rendering/Irrlicht/SPK_IRR_TrailData.h"

namespace SPK
{
namespace IRR
{
	namespace
	{
		// The clock births are stamped with wraps here, while a float still tells 0.5 ms apart.
		const double CLOCK_SECONDS = 4096.0;

		// Fields kept between two updates; a system left unstepped for longer ends its stopped trails at their last particle.
		const size_t FIELDS_KEPT = 8;

		// Below this a loop over particles stays on its thread, as in Group::updateParticles.
		const size_t PARALLEL_FROM = 5000;

		using namespace HLSL;

#define TRAIL_OUT(type) type&
#define TRAIL_ZERO(type) type()
#define TRAIL_EXCHANGE(target,value,old) { old = target; target = value; } // one birth per row and update, so no two threads meet here
#define TRAIL_RADIUS Radius

#define TRAIL_RULES_SOURCE
#include "Rendering/Irrlicht/SPK_IRR_TrailRules.hlsli"
#undef TRAIL_RULES_SOURCE

#define TRAIL_RULES_LINK
#define TRAIL_RULES_PIECES

		// The shared text as members, over the arrays of a CPU group.
		struct TrailRules
		{
			const GroupParticleView view;
			GpuTrailLink* links;
			uint* nextOf;
			uint* heads;
			const GpuTrailRow* rows;
			const uint* heldColor;
			float TrailClock, MaxPieceLength, Radius;
			size_t lookStride;
			const float* heldScale;

			bool trailAlive(uint slot) const { return slot < view.nbParticles; }
			float trailAge(uint slot) const { return view.ages[slot]; }
			float trailLife(uint slot) const { return view.lifeTimes[slot]; }
			float trailEnergy(uint slot) const { return view.energies[slot]; }
			float trailScale(uint slot) const { return view.parameters[PARAM_SCALE] ? view.parameters[PARAM_SCALE][slot] : 1.0f; }
			uint trailColor(uint slot) const { return view.colors[slot].getARGB(); }
			float3 trailPosition(uint slot) const { const Vector3D& p = view.positions[slot]; return float3(p.x,p.y,p.z); }
			float3 trailRowPosition(uint row) const { const float* p = rows[row].position; return float3(p[0],p[1],p[2]); }
			void trailHeldLook(uint row,uint& color,float& scale) const { color = heldColor[row * lookStride]; scale = heldScale[row * lookStride]; }

#include "Rendering/Irrlicht/SPK_IRR_TrailRules.hlsli"
		};

		void store(float (&to)[4],const float3& xyz,float w) { to[0] = xyz.x; to[1] = xyz.y; to[2] = xyz.z; to[3] = w; }

		template<typename F>
		void forEach(size_t nb,const F& f)
		{
			if (nb > PARALLEL_FROM)
				Concurrency::parallel_for(size_t(0),nb,f);
			else
				for (size_t i = 0; i < nb; ++i)
					f(i);
		}
	}

	TrailData::TrailData(size_t capacity) :
		links(capacity,GpuTrailLink()),
		nextOf(capacity,0),
		heads(capacity,0),
		linksMatch(true),
		born(capacity,0),
		firstStopped(0),
		update(0),
		nextUid(1),
		clock(0.0)
	{}

	void TrailData::dropLinks()
	{
		std::fill(links.begin(),links.end(),GpuTrailLink());
		std::fill(nextOf.begin(),nextOf.end(),0u);
		std::fill(heads.begin(),heads.end(),0u);
		linksMatch = true;
	}

	void TrailData::plan(float deltaTime,const std::vector<Ref<Emitter> >& emitters,const std::vector<unsigned int>& nbBorn,
		std::vector<unsigned int>& marks,std::vector<const Emitter*>& bearing,std::vector<unsigned int>& firstBirth)
	{
		clock = std::fmod(clock + deltaTime,CLOCK_SECONDS);
		++update;
		forEachRange(stopped.size(),[&](size_t,size_t first,size_t last)
		{
			for (size_t i = first; i < last; ++i)
			{
				rows[stopped[i]].uid = 0;
				sources[stopped[i]].emitter = Ref<Emitter>();
			}
		});
		freeRows.insert(freeRows.end(),stopped.begin(),stopped.end());
		stopped.clear();

		// Those that start take the rows left free, then new ones. A trail needs a particle to be seen, so rows beyond the capacity would never draw.
		const size_t nbEmitters = emitters.size();
		const size_t nbFree = freeRows.size(),nbRows = rows.size();
		const size_t nbLeft = nbFree + (links.size() > nbRows ? links.size() - nbRows : 0);
		const unsigned int firstUid = nextUid;
		steps.resize(nbEmitters);
		const auto isOn = [&](size_t i)
		{
			const Emitter& e = *emitters[i];
			return e.isActive() && (nbBorn[i] > 0 || (e.getFlow() > 0.0f && e.getCurrentTank() != 0));
		};
		const auto hasRow = [&](size_t i)
		{
			const unsigned int mark = marks[i];
			return mark != 0 && mark <= nbRows && rows[mark - 1].uid != 0 && sources[mark - 1].emitter.get() == emitters[i].get();
		};
		const size_t nbStarts = forEachRangeCounted<size_t>(nbEmitters,
			[&](size_t first,size_t last)
			{
				size_t nb = 0;
				for (size_t i = first; i < last; ++i)
				{
					const bool on = isOn(i);
					if (!hasRow(i))
						marks[i] = 0;
					steps[i] = on ? trailSourceStep(true,marks[i] != 0,nbBorn[i] > 0) : TRAIL_BEARS_NOTHING;
					if (!on)
						marks[i] = 0;
					nb += on && marks[i] == 0;
				}
				return nb;
			},
			[&](size_t nb)
			{
				const size_t nbTaken = std::min(nb,nbLeft);
				if (nbTaken > nbFree)
				{
					const Look plain = { 0xFFFFFFFFu,1.0f };
					rows.resize(nbRows + nbTaken - nbFree);
					sources.resize(rows.size());
					looks.resize(rows.size(),plain);
				}
			},
			[&](size_t first,size_t last,size_t start)
			{
				for (size_t i = first; i < last; ++i)
				{
					// Bearing nothing without a row is being off : one that is on and has none starts, and a start always bears
					if (marks[i] == 0)
					{
						if (steps[i] == TRAIL_BEARS_NOTHING)
							continue;
						const size_t place = start++;
						if (place >= nbLeft)
						{
							steps[i] = TRAIL_BEARS_NOTHING;
							continue;
						}
						const unsigned int taken = place < nbFree ? freeRows[nbFree - 1 - place] : static_cast<unsigned int>(nbRows + place - nbFree);
						marks[i] = taken + 1;
						sources[taken].emitter = emitters[i];
						const unsigned int uid = firstUid + static_cast<unsigned int>(place);
						rows[taken].uid = uid < firstUid ? uid + 1 : uid;
					}
					const Emitter& e = *emitters[i];
					sources[marks[i] - 1].seen = update;
					GpuTrailRow& r = rows[marks[i] - 1];
					const Vector3D position = e.getZone() ? e.getZone()->getTransformedPosition() : Vector3D();
					r.position[0] = position.x; r.position[1] = position.y; r.position[2] = position.z;
					r.size = e.getBirthSize();
					r.strength = e.getBirthStrength();
					r.life = e.getBirthLife();
				}
			});
		const size_t nbStarted = std::min(nbStarts,nbLeft);
		freeRows.resize(nbFree - std::min(nbStarted,nbFree));
		nextUid = firstUid + static_cast<unsigned int>(nbStarted);
		if (nextUid < firstUid)
			++nextUid;

		// Whoever was not seen has stopped, was removed or died: its trail ends where it last was, moved with the particles since.
		forEachRangeCounted<size_t>(rows.size(),
			[&](size_t first,size_t last)
			{
				size_t nb = 0;
				for (size_t row = first; row < last; ++row)
					nb += rows[row].uid != 0 && sources[row].seen != update;
				return nb;
			},
			[&](size_t nb) { stopped.resize(nb); },
			[&](size_t first,size_t last,size_t before)
			{
				for (size_t row = first; row < last; ++row)
					if (rows[row].uid != 0 && sources[row].seen != update)
						stopped[before++] = static_cast<unsigned int>(row);
			});
		const size_t nbLast = fields.size() > FIELDS_KEPT ? 0 : stopped.size();

		firstStopped = forEachRangeCounted<size_t>(nbEmitters,
			[&](size_t first,size_t last)
			{
				size_t nb = 0;
				for (size_t i = first; i < last; ++i)
					nb += steps[i] == TRAIL_BEARS;
				return nb;
			},
			[&](size_t nb)
			{
				bearing.resize(nb + nbLast);
				birthRows.resize(nb + nbLast);
			},
			[&](size_t first,size_t last,size_t before)
			{
				for (size_t i = first; i < last; ++i)
					if (steps[i] == TRAIL_BEARS)
					{
						bearing[before] = emitters[i].get();
						birthRows[before++] = marks[i];
					}
			});
		forEachRange(nbLast,[&](size_t,size_t first,size_t last)
		{
			for (size_t i = first; i < last; ++i)
			{
				GpuTrailRow& r = rows[stopped[i]];
				Vector3D position(r.position[0],r.position[1],r.position[2]);
				for (size_t f = 0; f < fields.size(); ++f)
					position += fields[f].evaluate(position);
				r.position[0] = position.x; r.position[1] = position.y; r.position[2] = position.z;
				bearing[firstStopped + i] = sources[stopped[i]].emitter.get();
				birthRows[firstStopped + i] = stopped[i] + 1;
			}
		});
		fields.clear();
		firstBirth.resize(bearing.size() + 1);
		forEachRange(firstBirth.size(),[&](size_t,size_t first,size_t last)
		{
			for (size_t i = first; i < last; ++i)
				firstBirth[i] = static_cast<unsigned int>(i);
		});
	}

	void TrailData::displace(const DisplacementField& field)
	{
		if (fields.size() <= FIELDS_KEPT)
			fields.push_back(field);
	}

	void TrailData::setBorn(Particle& particle,size_t birth)
	{
		born[particle.getIndex()] = birth == NO_BIRTH ? 1u : static_cast<unsigned int>(birth) + 2u;
		if (birth != NO_BIRTH && birth >= firstStopped)
		{
			const GpuTrailRow& r = rows[birthRows[birth] - 1];
			particle.position().set(r.position[0],r.position[1],r.position[2]);
		}
	}

	void TrailData::linkBirths(Group& group)
	{
		if (!linksMatch)
			dropLinks();
		const GroupParticleView view = group.acquireParticleView();
		TrailRules rules = { view,links.data(),nextOf.data(),heads.data(),rows.data() };
		rules.TrailClock = getClock();
		forEach(view.nbParticles,[&](size_t i)
		{
			if (born[i] == 0)
				return;
			const unsigned int row = born[i] == 1 ? 0u : birthRows[born[i] - 2];
			born[i] = 0;
			view.lifeTimes[i] = rules.trailLink(static_cast<unsigned int>(i),row,view.lifeTimes[i]);
			if (row == 0)
				return;
			looks[row - 1].color = rules.trailColor(static_cast<unsigned int>(i));
			looks[row - 1].scale = rules.trailScale(static_cast<unsigned int>(i));
		});
	}

	void TrailData::getPieces(const Group& group,float maxPieceLength,std::vector<GpuTrailRecord>* records,Vector3D* low,Vector3D* high) const
	{
		const GroupParticleView view = const_cast<Group&>(group).acquireParticleView();
		TrailRules rules = { view,const_cast<GpuTrailLink*>(links.data()),const_cast<unsigned int*>(nextOf.data()),const_cast<unsigned int*>(heads.data()),rows.data() };
		rules.MaxPieceLength = maxPieceLength;
		rules.Radius = group.getGraphicalRadius();
		rules.lookStride = sizeof(Look) / sizeof(float);
		rules.heldColor = looks.empty() ? NULL : &looks[0].color;
		rules.heldScale = looks.empty() ? NULL : &looks[0].scale;

		// Each particle fills its own place, then the holes are closed.
		std::vector<TrailRules::TrailPiece> pieces(view.nbParticles);
		std::vector<char> drawn(view.nbParticles,0);
		forEach(view.nbParticles,[&](size_t i)
		{
			drawn[i] = links[i].uid != 0 && rules.trailPiece(static_cast<unsigned int>(i),pieces[i]);
		});
		if (records)
			records->clear();
		for (size_t i = 0; i < pieces.size(); ++i)
		{
			if (!drawn[i])
				continue;
			const TrailRules::TrailPiece& p = pieces[i];
			if (low) low->setMin(Vector3D(p.low.x,p.low.y,p.low.z));
			if (high) high->setMax(Vector3D(p.high.x,p.high.y,p.high.z));
			if (!records)
				continue;
			GpuTrailRecord r;
			store(r.older,p.a.position,p.a.share);
			store(r.newer,p.b.position,p.b.share);
			store(r.olderTangent,p.tangentA,p.a.strength);
			store(r.newerTangent,p.tangentB,p.b.strength);
			r.widthsFlagsSeed[0] = p.a.halfWidth; r.widthsFlagsSeed[1] = p.b.halfWidth;
			r.widthsFlagsSeed[2] = static_cast<float>(p.flags); r.widthsFlagsSeed[3] = p.seed;
			r.born[0] = p.born.x; r.born[1] = p.born.y;
			r.colors[0] = p.a.color; r.colors[1] = p.b.color;
			records->push_back(r);
		}
	}

	void TrailData::takeLinks(Group& group,const GpuTrailLink* gpuLinks,const unsigned int* gpuNext,const unsigned int* gpuHeads,const std::vector<unsigned int>& moved)
	{
		const size_t capacity = links.size();
		const auto at = [&](unsigned int slot) { return slot != 0 && slot <= capacity ? moved[slot - 1] : 0u; };
		std::fill(links.begin(),links.end(),GpuTrailLink());
		std::fill(nextOf.begin(),nextOf.end(),0u);
		std::fill(born.begin(),born.end(),0u);
		for (size_t i = 0; i < capacity; ++i)
			if (moved[i] != 0)
			{
				GpuTrailLink link = gpuLinks[i];
				link.prev = at(link.prev);
				links[moved[i] - 1] = link;
				nextOf[moved[i] - 1] = at(gpuNext[i]);
			}
		const GroupParticleView view = group.acquireParticleView();
		for (size_t row = 0; row < capacity; ++row)
		{
			heads[row] = at(gpuHeads[row]);
			if (row >= looks.size() || heads[row] == 0)
				continue;
			// The newest particle's look, until the row bears again.
			looks[row].color = view.colors[heads[row] - 1].getARGB();
			looks[row].scale = view.parameters[PARAM_SCALE] ? view.parameters[PARAM_SCALE][heads[row] - 1] : 1.0f;
		}
		linksMatch = true;
	}

	void TrailData::swap(size_t index0,size_t index1)
	{
		if (index0 == index1)
			return;
		const unsigned int a = static_cast<unsigned int>(index0) + 1,b = static_cast<unsigned int>(index1) + 1;
		const auto moved = [&](unsigned int slot) { return slot == a ? b : slot == b ? a : slot; };

		// Whoever names one of the two follows it; all are found before any is changed.
		unsigned int* names[6];
		int nb = 0;
		const unsigned int both[2] = { a,b };
		for (int i = 0; i < 2; ++i)
		{
			const unsigned int slot = both[i];
			const GpuTrailLink& link = links[slot - 1];
			const unsigned int next = nextOf[slot - 1];
			if (link.prev != 0 && moved(link.prev) == link.prev && nextOf[link.prev - 1] == slot)
				names[nb++] = &nextOf[link.prev - 1];
			if (next != 0 && moved(next) == next && links[next - 1].prev == slot)
				names[nb++] = &links[next - 1].prev;
			if (link.uid != 0 && heads[link.row] == slot)
				names[nb++] = &heads[link.row];
		}
		for (int i = 0; i < nb; ++i)
			*names[i] = moved(*names[i]);
		std::swap(links[index0],links[index1]);
		std::swap(nextOf[index0],nextOf[index1]);
		std::swap(born[index0],born[index1]);
		links[index0].prev = moved(links[index0].prev);
		links[index1].prev = moved(links[index1].prev);
		nextOf[index0] = moved(nextOf[index0]);
		nextOf[index1] = moved(nextOf[index1]);
	}
}}
