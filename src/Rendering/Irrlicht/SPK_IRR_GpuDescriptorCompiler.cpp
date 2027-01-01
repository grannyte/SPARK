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

#include <algorithm>
#include <SPARK_Core.h>
#include <SPARK.h>
#include "Rendering/Irrlicht/SPK_IRR_GpuDescriptorCompiler.h"

namespace SPK
{
namespace IRR
{
	namespace
	{
		/** @return the zone a NormalEmitter takes its directions from if it has its own, else NULL */
		const Zone* normalZoneOf(const Emitter* emitter)
		{
			const NormalEmitter* normal = dynamic_cast<const NormalEmitter*>(emitter);
			return normal ? normal->getNormalZone().get() : NULL;
		}

		inline void setV4(float* dst, float x, float y, float z, float w)
		{
			dst[0] = x; dst[1] = y; dst[2] = z; dst[3] = w;
		}

		inline void setV3(float* dst, const Vector3D& v, float w)
		{
			dst[0] = v.x; dst[1] = v.y; dst[2] = v.z; dst[3] = w;
		}

		inline float floatFromBits(unsigned int u)
		{
			return *reinterpret_cast<float*>(&u);
		}

		// Upper bound of every value a compiled float interpolator can produce; 1 when it never runs,
		// matching the default GpuParticle.params the GPU spawns a particle with.
		float maxCompiledFloat(const GpuInterpolatorDesc& d, const std::vector<GpuGraphKey>& keys)
		{
			float result = 1.0f;
			const unsigned int kind = d.kindGraphAxis[0];
			if (kind == GPU_INTERP_DEFAULT_INIT)
			{
				result = floatFromBits(d.values[0]);
			}
			else if (kind == GPU_INTERP_RANDOM_INIT || kind == GPU_INTERP_SIMPLE)
			{
				result = std::max(floatFromBits(d.values[0]), floatFromBits(d.values[1]));
			}
			else if (kind == GPU_INTERP_RANDOM)
			{
				result = std::max(floatFromBits(d.values[1]), floatFromBits(d.values[3]));
			}
			else if (kind == GPU_INTERP_GRAPH)
			{
				result = 0.0f;
				const unsigned int first = d.kindGraphAxis[1], count = d.kindGraphAxis[2];
				for (unsigned int i = first; i < first + count && i < keys.size(); ++i)
					result = std::max(result, std::max(floatFromBits(keys[i].y0), floatFromBits(keys[i].y1)));
			}
			return result;
		}
	}

	GpuDescriptorSet::GpuDescriptorSet() :
		hasUnsupportedActions(false)
	{
		clear();
	}

	void GpuDescriptorSet::clear()
	{
		emitters.clear();
		nbBearing = 0;
		zones.clear();
		modifiers.clear();
		forceDomains.clear();
		graphKeys.clear();
		emissions.clear();
		emissionTargets.clear();
		zoneIndices.clear();
		emitterIndices.clear();
		hasUnsupportedActions = false;
		hasCollider = false;
		collider = GpuModifierDesc();
		nbPreCollisionModifiers = 0;
		maxParamScale = 1.0f;

		interpolators.assign(6, GpuInterpolatorDesc());
		for (size_t i = 0; i < interpolators.size(); ++i)
		{
			interpolators[i].kindGraphAxis[0] = GPU_INTERP_NONE;
			interpolators[i].kindGraphAxis[1] = 0;
			interpolators[i].kindGraphAxis[2] = 0;
			interpolators[i].kindGraphAxis[3] = 0;
		}
	}

	//////////
	// Zone //
	//////////

	GpuZoneDesc GpuDescriptorSet::makeZoneDesc(const Zone* zone) const
	{
		GpuZoneDesc d = GpuZoneDesc();

		if (zone == NULL)
		{
			setV4(d.posType, 0.0f, 0.0f, 0.0f, (float)GPU_ZONE_POINT);
			return d;
		}

		const Vector3D& pos = zone->getTransformedPosition();

		if (const Sphere* sphere = dynamic_cast<const Sphere*>(zone))
		{
			setV4(d.posType, pos.x, pos.y, pos.z, (float)GPU_ZONE_SPHERE);
			setV4(d.params, sphere->getRadius(), 0.0f, 0.0f, 0.0f);
		}
		else if (const Plane* plane = dynamic_cast<const Plane*>(zone))
		{
			setV4(d.posType, pos.x, pos.y, pos.z, (float)GPU_ZONE_PLANE);
			setV3(d.axisX, plane->getTransformedNormal(), 0.0f);
		}
		else if (const Box* box = dynamic_cast<const Box*>(zone))
		{
			setV4(d.posType, pos.x, pos.y, pos.z, (float)GPU_ZONE_BOX);
			setV3(d.params, box->getDimensions(), 0.0f);
			setV3(d.axisX, box->getTransformedXAxis(), 0.0f);
			setV3(d.axisY, box->getTransformedYAxis(), 0.0f);
			setV3(d.axisZ, box->getTransformedZAxis(), 0.0f);
		}
		else if (const Cylinder* cyl = dynamic_cast<const Cylinder*>(zone))
		{
			setV4(d.posType, pos.x, pos.y, pos.z, (float)GPU_ZONE_CYLINDER);
			setV4(d.params, cyl->getRadius(), cyl->getHeight(), 0.0f, 0.0f);
			setV3(d.axisX, cyl->getTransformedAxis(), 0.0f);
			setV3(d.axisY, cyl->getTransformedNormal(), 0.0f);
			setV3(d.axisZ, cyl->getTransformedCoNormal(), 0.0f);
		}
		else if (const Ring* ring = dynamic_cast<const Ring*>(zone))
		{
			setV4(d.posType, pos.x, pos.y, pos.z, (float)GPU_ZONE_RING);
			setV4(d.params, ring->getMinRadius(), ring->getMaxRadius(), 0.0f, 0.0f);
			setV3(d.axisX, ring->getTransformedNormal(), 0.0f);
		}
		else // Point, or anything else unsupported: treated as a Point (matches the NULL fallback)
		{
			setV4(d.posType, pos.x, pos.y, pos.z, (float)GPU_ZONE_POINT);
		}

		return d;
	}

	unsigned int GpuDescriptorSet::addZone(const Zone* zone)
	{
		const auto added = zoneIndices.emplace(zone, (unsigned int)zones.size());
		if (added.second)
			zones.push_back(makeZoneDesc(zone));
		return added.first->second;
	}

	bool GpuDescriptorSet::isSupportedZone(const Zone* zone)
	{
		if (zone == NULL)
			return true; // NULL -> default Point
		return dynamic_cast<const Point*>(zone) != NULL
			|| dynamic_cast<const Sphere*>(zone) != NULL
			|| dynamic_cast<const Plane*>(zone) != NULL
			|| dynamic_cast<const Box*>(zone) != NULL
			|| dynamic_cast<const Cylinder*>(zone) != NULL
			|| dynamic_cast<const Ring*>(zone) != NULL;
	}

	/////////////
	// Emitter //
	/////////////

	GpuEmitterDesc GpuDescriptorSet::makeEmitterDesc(const Emitter* emitter, unsigned int zoneIndex, unsigned int normalZoneIndex) const
	{
		GpuEmitterDesc d = GpuEmitterDesc();

		const Vector3D& pos = emitter->getZone() ? emitter->getZone()->getTransformedPosition() : Vector3D();
		setV4(d.posFull, pos.x, pos.y, pos.z, emitter->isFullZone() ? 1.0f : 0.0f);
		setV4(d.forceTypeZone, emitter->getForceMin(), emitter->getForceMax(), 0.0f, (float)zoneIndex);

		if (const SphericEmitter* sph = dynamic_cast<const SphericEmitter*>(emitter))
		{
			d.forceTypeZone[2] = (float)GPU_EMITTER_SPHERIC;
			const float* m = sph->getMatrix();
			setV4(d.axis0, m[0], m[1], m[2], 0.0f);
			setV4(d.axis1, m[3], m[4], m[5], 0.0f);
			setV4(d.axis2, m[6], m[7], m[8], 0.0f);
			setV4(d.extra, sph->getCosAngleMin(), sph->getCosAngleMax(), 0.0f, 0.0f);
		}
		else if (const StraightEmitter* str = dynamic_cast<const StraightEmitter*>(emitter))
		{
			d.forceTypeZone[2] = (float)GPU_EMITTER_STRAIGHT;
			setV3(d.axis0, str->getTransformedDirection(), 0.0f);
		}
		else if (dynamic_cast<const RandomEmitter*>(emitter) != NULL)
		{
			d.forceTypeZone[2] = (float)GPU_EMITTER_RANDOM;
		}
		else if (const NormalEmitter* norm = dynamic_cast<const NormalEmitter*>(emitter))
		{
			d.forceTypeZone[2] = (float)GPU_EMITTER_NORMAL;
			setV4(d.extra, norm->isInverted() ? 1.0f : 0.0f, (float)normalZoneIndex, 0.0f, 0.0f);
		}
		else // StaticEmitter, or anything else unsupported: treated as Static (no initial velocity)
		{
			d.forceTypeZone[2] = (float)GPU_EMITTER_STATIC;
		}

		return d;
	}

	unsigned int GpuDescriptorSet::addEmitter(const Emitter* emitter)
	{
		const auto found = emitterIndices.find(emitter);
		if (found != emitterIndices.end())
			return found->second;
		const unsigned int zone = addZone(emitter->getZone().get());
		const Zone* normalZone = normalZoneOf(emitter);
		const unsigned int normalZoneIndex = normalZone ? addZone(normalZone) : 0xFFFFFFFFu;
		const unsigned int index = (unsigned int)emitters.size();
		emitters.push_back(makeEmitterDesc(emitter, zone, normalZoneIndex));
		emitterIndices[emitter] = index;
		return index;
	}

	void GpuDescriptorSet::reserveBearing(size_t nb)
	{
		nbBearing = nb;
		emitters.resize(nb);
	}

	void GpuDescriptorSet::setBearing(const Emitter* const* bearing, const std::vector<Vector3D>& points)
	{
		const size_t firstPoint = nbBearing - points.size();
		const size_t firstZone = zones.size();
		forEachRangeCounted<size_t>(nbBearing,
			[&](size_t first, size_t last)
			{
				size_t nb = 0;
				for (size_t i = first; i < last; ++i)
					nb += normalZoneOf(bearing[i]) != NULL;
				return nb;
			},
			[&](size_t nbNormalZones) { zones.resize(firstZone + nbBearing + nbNormalZones); },
			[&](size_t first, size_t last, size_t before)
			{
				for (size_t i = first; i < last; ++i)
				{
					const size_t zone = firstZone + i;
					const Zone* normalZone = normalZoneOf(bearing[i]);
					const size_t normal = firstZone + nbBearing + before;
					if (normalZone)
					{
						zones[normal] = makeZoneDesc(normalZone);
						++before;
					}
					emitters[i] = makeEmitterDesc(bearing[i], (unsigned int)zone, normalZone ? (unsigned int)normal : 0xFFFFFFFFu);
					if (i < firstPoint)
						zones[zone] = makeZoneDesc(bearing[i]->getZone().get());
					else
					{
						const Vector3D& p = points[i - firstPoint];
						zones[zone] = GpuZoneDesc();
						setV4(zones[zone].posType, p.x, p.y, p.z, (float)GPU_ZONE_POINT);
						for (int c = 0; c < 3; ++c)
							emitters[i].posFull[c] = zones[zone].posType[c];
					}
				}
			});
	}

	bool GpuDescriptorSet::isSupportedEmitter(const Emitter* emitter)
	{
		if (emitter == NULL)
			return true;
		return dynamic_cast<const StaticEmitter*>(emitter) != NULL
			|| dynamic_cast<const StraightEmitter*>(emitter) != NULL
			|| dynamic_cast<const SphericEmitter*>(emitter) != NULL
			|| dynamic_cast<const RandomEmitter*>(emitter) != NULL
			|| dynamic_cast<const NormalEmitter*>(emitter) != NULL;
	}

	//////////////
	// Modifier //
	//////////////

	bool GpuDescriptorSet::isSupportedModifier(const Modifier* modifier)
	{
		if (modifier == NULL)
			return true;
		return dynamic_cast<const Gravity*>(modifier) != NULL
			|| dynamic_cast<const Friction*>(modifier) != NULL
			|| dynamic_cast<const LinearForce*>(modifier) != NULL
			|| dynamic_cast<const PointMass*>(modifier) != NULL
			|| dynamic_cast<const Vortex*>(modifier) != NULL
			|| dynamic_cast<const Rotator*>(modifier) != NULL
			|| dynamic_cast<const Obstacle*>(modifier) != NULL
			|| dynamic_cast<const Destroyer*>(modifier) != NULL
			|| dynamic_cast<const RandomForce*>(modifier) != NULL
			|| dynamic_cast<const DomainForce*>(modifier) != NULL
			|| dynamic_cast<const Collider*>(modifier) != NULL;
		// Neither Collider nor EmitterAttacher is a modifiers[] entry: the first compiles into
		// collider (its own grid pass), the second into emissions[] via addAttacher().
	}

	bool GpuDescriptorSet::addModifier(const Modifier* modifier, unsigned int dataSlot, const Group& group)
	{
		if (const Collider* col = dynamic_cast<const Collider*>(modifier))
		{
			collider = GpuModifierDesc();
			collider.typeZoneTest[0] = (float)GPU_MODIFIER_COLLIDER;
			collider.typeZoneTest[1] = -1.0f;
			collider.typeZoneTest[3] = -1.0f;
			collider.v0[0] = col->getElasticity();
			hasCollider = true;
			return true;
		}
		if (dynamic_cast<const EmitterAttacher*>(modifier) != NULL)
			return true; // compiled by addAttacher() instead; never a per-particle modifiers[] entry

		GpuModifierDesc d = GpuModifierDesc();
		d.typeZoneTest[1] = -1.0f;
		d.typeZoneTest[3] = -1.0f;

		if (const Gravity* g = dynamic_cast<const Gravity*>(modifier))
		{
			d.typeZoneTest[0] = (float)GPU_MODIFIER_GRAVITY;
			setV3(d.v0, g->getTransformedValue(), 0.0f);
		}
		else if (const Friction* f = dynamic_cast<const Friction*>(modifier))
		{
			d.typeZoneTest[0] = (float)GPU_MODIFIER_FRICTION;
			setV4(d.v0, f->getValue(), 0.0f, 0.0f, 0.0f);
		}
		else if (const LinearForce* lf = dynamic_cast<const LinearForce*>(modifier))
		{
			d.typeZoneTest[0] = (float)GPU_MODIFIER_LINEAR_FORCE;
			if (lf->getZone())
			{
				d.typeZoneTest[1] = (float)addZone(lf->getZone().get());
				d.typeZoneTest[2] = (float)lf->getZoneTest();
			}
			else
			{
				d.typeZoneTest[2] = (float)ZONE_TEST_ALWAYS;
			}
			setV3(d.v0, lf->getTransformedValue(), 0.0f);

			// realCoef mirrors LinearForce::modify's coef * physicalRadius^factor for PARAM_SCALE
			float realCoef = lf->getCoef();
			if (lf->getParam() == PARAM_SCALE)
				for (int i = 0; i < lf->getFactor(); ++i)
					realCoef *= group.getPhysicalRadius();

			setV4(d.v1, lf->isRelative() ? 1.0f : 0.0f, lf->isSquaredSpeedUsed() ? 1.0f : 0.0f, realCoef, (float)lf->getParam());
			setV4(d.v2, (float)lf->getFactor(), 0.0f, 0.0f, 0.0f);
		}
		else if (const PointMass* pm = dynamic_cast<const PointMass*>(modifier))
		{
			d.typeZoneTest[0] = (float)GPU_MODIFIER_POINT_MASS;
			setV3(d.v0, pm->getTransformedPosition(), 0.0f);
			setV4(d.v1, pm->getMass(), pm->getOffset(), 0.0f, 0.0f);
		}
		else if (const Vortex* vt = dynamic_cast<const Vortex*>(modifier))
		{
			d.typeZoneTest[0] = (float)GPU_MODIFIER_VORTEX;
			setV3(d.v0, vt->getTransformedPosition(), 0.0f);
			setV3(d.v1, vt->getTransformedDirection(), 0.0f);
			unsigned int flagBits = 0;
			if (vt->isRotationSpeedAngular()) flagBits |= 1;
			if (vt->isAttractionSpeedLinear()) flagBits |= 2;
			if (vt->isParticleKillingEnabled()) flagBits |= 4;
			setV4(d.v2, vt->getRotationSpeed(), vt->getAttractionSpeed(), vt->getEyeRadius(), (float)flagBits);
		}
		else if (dynamic_cast<const Rotator*>(modifier) != NULL)
		{
			d.typeZoneTest[0] = (float)GPU_MODIFIER_ROTATOR;
		}
		else if (const Obstacle* ob = dynamic_cast<const Obstacle*>(modifier))
		{
			d.typeZoneTest[0] = (float)GPU_MODIFIER_OBSTACLE;
			d.typeZoneTest[1] = (float)addZone(ob->getZone().get());
			d.typeZoneTest[2] = (float)ob->getZoneTest();
			setV4(d.v0, ob->getBouncingRatio(), ob->getFriction(), 0.0f, 0.0f);
		}
		else if (const Destroyer* de = dynamic_cast<const Destroyer*>(modifier))
		{
			d.typeZoneTest[0] = (float)GPU_MODIFIER_DESTROYER;
			d.typeZoneTest[1] = (float)addZone(de->getZone().get());
			d.typeZoneTest[2] = (float)de->getZoneTest();
		}
		else if (const RandomForce* rf = dynamic_cast<const RandomForce*>(modifier))
		{
			d.typeZoneTest[0] = (float)GPU_MODIFIER_RANDOM_FORCE;
			d.typeZoneTest[3] = (float)dataSlot;
			setV3(d.v0, rf->getTransformedMinVector(), 0.0f);
			setV3(d.v1, rf->getTransformedMaxVector(), 0.0f);
			setV4(d.v2, rf->getMinPeriod(), rf->getMaxPeriod(), 0.0f, 0.0f);
		}
		else if (const DomainForce* df = dynamic_cast<const DomainForce*>(modifier))
		{
			d.typeZoneTest[0] = (float)GPU_MODIFIER_DOMAIN_FORCE;
			d.typeZoneTest[3] = (float)dataSlot;
			setV4(d.v0, df->getGravity(), df->getDrag(), df->getLift(), 0.0f);
			if (const DomainForceTable* table = df->getTable().get())
			{
				setV4(d.v1, (float)table->getNbHolding(), (float)table->getDomains().size(), (float)forceDomains.size(), 0.0f);
				for (const DomainForceTable::Domain& from : table->getDomains())
				{
					GpuForceDomain g;
					setV3(g.originRadiusSq, from.origin, from.radiusSq);
					setV3(g.axisShape, from.axis, (float)from.shape);
					setV3(g.radialRadius, from.radial, from.originRadius);
					setV4(g.bandEdges, from.innerOffset, from.outerOffset, from.lowHeight, from.highHeight);
					setV4(g.pullAir, from.strength, from.coreRadius, from.airDensity, from.airRadius);
					setV4(g.air, from.polarRadius, from.scaleHeight, from.airTop, from.densityCap);
					setV3(g.motionTag, from.motion, from.tag);
					setV3(g.spin, from.spin, 0.0f);
					setV3(g.turn, from.turn, 0.0f);
					forceDomains.push_back(g);
				}
			}
		}
		else
		{
			return false; // Collider/EmitterAttacher/unknown
		}

		modifiers.push_back(d);
		// Group sorts its modifiers by priority, so the pre-collision ones are always a prefix.
		if (modifier->getPriority() < MODIFIER_PRIORITY_COLLISION)
			++nbPreCollisionModifiers;
		return true;
	}

	//////////////////
	// Interpolator //
	//////////////////

	bool GpuDescriptorSet::isSupportedInterpolator(const SPKObject* interp)
	{
		if (interp == NULL)
			return true;
		return dynamic_cast<const ColorDefaultInitializer*>(interp) != NULL
			|| dynamic_cast<const ColorRandomInitializer*>(interp) != NULL
			|| dynamic_cast<const ColorSimpleInterpolator*>(interp) != NULL
			|| dynamic_cast<const ColorRandomInterpolator*>(interp) != NULL
			|| dynamic_cast<const ColorGraphInterpolator*>(interp) != NULL
			|| dynamic_cast<const FloatDefaultInitializer*>(interp) != NULL
			|| dynamic_cast<const FloatRandomInitializer*>(interp) != NULL
			|| dynamic_cast<const FloatSimpleInterpolator*>(interp) != NULL
			|| dynamic_cast<const FloatRandomInterpolator*>(interp) != NULL
			|| dynamic_cast<const FloatGraphInterpolator*>(interp) != NULL;
	}

	namespace
	{
		// GraphInterpolator's public API addresses entries by id (insertion order, not x order)
		// and keeps its own x-sorted index privately; sort a local copy so graphKeys are ascending
		// in x the way SparkParticlesCommon.hlsli's bracket search assumes.
		struct SortableKey { float x; unsigned int y0, y1; };
		struct SortableKeyLess
		{
			bool operator()(const SortableKey& a, const SortableKey& b) const { return a.x < b.x; }
		};
	}

	bool GpuDescriptorSet::compileColorInterpolatorDesc(const ColorInterpolator* interp, GpuInterpolatorDesc& out)
	{
		out = GpuInterpolatorDesc();

		if (interp == NULL)
		{
			out.kindGraphAxis[0] = GPU_INTERP_NONE;
			return true;
		}

		if (const ColorDefaultInitializer* di = dynamic_cast<const ColorDefaultInitializer*>(interp))
		{
			out.kindGraphAxis[0] = GPU_INTERP_DEFAULT_INIT;
			out.values[0] = di->getDefaultValue().getARGB();
			return true;
		}
		if (const ColorRandomInitializer* ri = dynamic_cast<const ColorRandomInitializer*>(interp))
		{
			out.kindGraphAxis[0] = GPU_INTERP_RANDOM_INIT;
			out.values[0] = ri->getMinValue().getARGB();
			out.values[1] = ri->getMaxValue().getARGB();
			return true;
		}
		if (const ColorSimpleInterpolator* si = dynamic_cast<const ColorSimpleInterpolator*>(interp))
		{
			out.kindGraphAxis[0] = GPU_INTERP_SIMPLE;
			out.values[0] = si->getBirthValue().getARGB();
			out.values[1] = si->getDeathValue().getARGB();
			return true;
		}
		if (const ColorRandomInterpolator* rdi = dynamic_cast<const ColorRandomInterpolator*>(interp))
		{
			out.kindGraphAxis[0] = GPU_INTERP_RANDOM;
			out.values[0] = rdi->getMinBirthValue().getARGB();
			out.values[1] = rdi->getMaxBirthValue().getARGB();
			out.values[2] = rdi->getMinDeathValue().getARGB();
			out.values[3] = rdi->getMaxDeathValue().getARGB();
			return true;
		}
		if (const ColorGraphInterpolator* gi = dynamic_cast<const ColorGraphInterpolator*>(interp))
		{
			out.kindGraphAxis[0] = GPU_INTERP_GRAPH;
			out.kindGraphAxis[3] = (unsigned int)gi->getType();
			unsigned int n = gi->getNbEntries();
			std::vector<SortableKey> sorted;
			sorted.reserve(n);
			for (unsigned int id = 0; id < n; ++id)
			{
				SortableKey sk;
				sk.x = gi->getX(id);
				sk.y0 = gi->getY0(id).getARGB();
				sk.y1 = gi->getY1(id).getARGB();
				sorted.push_back(sk);
			}
			std::sort(sorted.begin(), sorted.end(), SortableKeyLess());
			unsigned int first = (unsigned int)graphKeys.size();
			for (size_t i = 0; i < sorted.size(); ++i)
			{
				GpuGraphKey k;
				k.x = *reinterpret_cast<unsigned int*>(&sorted[i].x);
				k.y0 = sorted[i].y0;
				k.y1 = sorted[i].y1;
				k.pad = 0;
				graphKeys.push_back(k);
			}
			out.kindGraphAxis[1] = first;
			out.kindGraphAxis[2] = n;
			out.extra[0] = gi->isLoopingEnabled() ? 1u : 0u;
			float scaleVar = gi->getScaleXVariation();
			float offsetVar = gi->getOffsetXVariation();
			out.extra[1] = *reinterpret_cast<unsigned int*>(&scaleVar);
			out.extra[2] = *reinterpret_cast<unsigned int*>(&offsetVar);
			out.extra[3] = (unsigned int)gi->getInterpolatorParam();
			return true;
		}
		return false;
	}

	bool GpuDescriptorSet::compileParamInterpolatorDesc(const FloatInterpolator* interp, Param p, GpuInterpolatorDesc& out)
	{
		out = GpuInterpolatorDesc();

		if (interp == NULL)
		{
			out.kindGraphAxis[0] = GPU_INTERP_NONE;
			return true;
		}

		if (const FloatDefaultInitializer* di = dynamic_cast<const FloatDefaultInitializer*>(interp))
		{
			out.kindGraphAxis[0] = GPU_INTERP_DEFAULT_INIT;
			float v = di->getDefaultValue();
			out.values[0] = *reinterpret_cast<unsigned int*>(&v);
			return true;
		}
		if (const FloatRandomInitializer* ri = dynamic_cast<const FloatRandomInitializer*>(interp))
		{
			out.kindGraphAxis[0] = GPU_INTERP_RANDOM_INIT;
			float mn = ri->getMinValue(), mx = ri->getMaxValue();
			out.values[0] = *reinterpret_cast<unsigned int*>(&mn);
			out.values[1] = *reinterpret_cast<unsigned int*>(&mx);
			return true;
		}
		if (const FloatSimpleInterpolator* si = dynamic_cast<const FloatSimpleInterpolator*>(interp))
		{
			out.kindGraphAxis[0] = GPU_INTERP_SIMPLE;
			float b = si->getBirthValue(), dth = si->getDeathValue();
			out.values[0] = *reinterpret_cast<unsigned int*>(&b);
			out.values[1] = *reinterpret_cast<unsigned int*>(&dth);
			return true;
		}
		if (const FloatRandomInterpolator* rdi = dynamic_cast<const FloatRandomInterpolator*>(interp))
		{
			out.kindGraphAxis[0] = GPU_INTERP_RANDOM;
			float mnb = rdi->getMinBirthValue(), mxb = rdi->getMaxBirthValue();
			float mnd = rdi->getMinDeathValue(), mxd = rdi->getMaxDeathValue();
			out.values[0] = *reinterpret_cast<unsigned int*>(&mnb);
			out.values[1] = *reinterpret_cast<unsigned int*>(&mxb);
			out.values[2] = *reinterpret_cast<unsigned int*>(&mnd);
			out.values[3] = *reinterpret_cast<unsigned int*>(&mxd);
			return true;
		}
		if (const FloatGraphInterpolator* gi = dynamic_cast<const FloatGraphInterpolator*>(interp))
		{
			out.kindGraphAxis[0] = GPU_INTERP_GRAPH;
			out.kindGraphAxis[3] = (unsigned int)gi->getType();
			unsigned int n = gi->getNbEntries();
			std::vector<SortableKey> sorted;
			sorted.reserve(n);
			for (unsigned int id = 0; id < n; ++id)
			{
				float y0f = gi->getY0(id), y1f = gi->getY1(id);
				SortableKey sk;
				sk.x = gi->getX(id);
				sk.y0 = *reinterpret_cast<unsigned int*>(&y0f);
				sk.y1 = *reinterpret_cast<unsigned int*>(&y1f);
				sorted.push_back(sk);
			}
			std::sort(sorted.begin(), sorted.end(), SortableKeyLess());
			unsigned int first = (unsigned int)graphKeys.size();
			for (size_t i = 0; i < sorted.size(); ++i)
			{
				GpuGraphKey k;
				k.x = *reinterpret_cast<unsigned int*>(&sorted[i].x);
				k.y0 = sorted[i].y0;
				k.y1 = sorted[i].y1;
				k.pad = 0;
				graphKeys.push_back(k);
			}
			out.kindGraphAxis[1] = first;
			out.kindGraphAxis[2] = n;
			out.extra[0] = gi->isLoopingEnabled() ? 1u : 0u;
			float scaleVar = gi->getScaleXVariation();
			float offsetVar = gi->getOffsetXVariation();
			out.extra[1] = *reinterpret_cast<unsigned int*>(&scaleVar);
			out.extra[2] = *reinterpret_cast<unsigned int*>(&offsetVar);
			out.extra[3] = (unsigned int)gi->getInterpolatorParam();
			return true;
		}
		return false;
	}

	bool GpuDescriptorSet::setColorInterpolator(const ColorInterpolator* interp)
	{
		GpuInterpolatorDesc d;
		if (!compileColorInterpolatorDesc(interp, d))
			return false;
		interpolators[0] = d;
		return true;
	}

	bool GpuDescriptorSet::setParamInterpolator(Param p, const FloatInterpolator* interp)
	{
		if (p < PARAM_SCALE || p > PARAM_ROTATION_SPEED)
			return false;
		GpuInterpolatorDesc d;
		if (!compileParamInterpolatorDesc(interp, p, d))
			return false;
		interpolators[1 + (size_t)p] = d;
		if (p == PARAM_SCALE)
			maxParamScale = maxCompiledFloat(d, graphKeys);
		return true;
	}

	////////////
	// Action //
	////////////

	bool GpuDescriptorSet::isSupportedAction(const Action* action)
	{
		if (action == NULL)
			return true;
		if (dynamic_cast<const SpawnParticlesAction*>(action) != NULL)
			return true;
		if (const ActionSet* set = dynamic_cast<const ActionSet*>(action))
		{
			for (size_t i = 0; i < set->getNbActions(); ++i)
				if (!isSupportedAction(set->getAction(i).get()))
					return false;
			return true;
		}
		return false; // a user-defined Action subclass runs C++ per particle and stays on the CPU
	}

	bool GpuDescriptorSet::isSupportedAttacher(const EmitterAttacher* attacher, std::string& reason)
	{
		if (attacher == NULL)
			return true;
		if (!attacher->getTargetGroup() || !attacher->getEmitter())
		{
			reason = "EmitterAttacher with no target group or no base emitter";
			return false;
		}
		if (attacher->isEmitterOrientationEnabled())
		{
			// The per-particle look/up frame would have to re-derive the emitter's transformed axes
			// on the GPU; only the zone translation is reproduced today.
			reason = "EmitterAttacher with orientation enabled";
			return false;
		}
		if (attacher->getEmitter()->getMinTank() >= 0)
		{
			// The CPU keeps one tank per particle (EmitterData copies the emitter); there is no
			// per-particle tank field on the GPU, so only an infinite tank is exact.
			reason = "EmitterAttacher with a finite-tank base emitter";
			return false;
		}
		if (!isSupportedEmitter(attacher->getEmitter().get()))
		{
			reason = "EmitterAttacher base emitter";
			return false;
		}
		if (!isSupportedZone(attacher->getEmitter()->getZone().get()))
		{
			reason = "EmitterAttacher base emitter zone";
			return false;
		}
		return true;
	}

	bool GpuDescriptorSet::addAttacher(const EmitterAttacher* attacher)
	{
		std::string reason;
		if (!isSupportedAttacher(attacher, reason))
			return false;
		if (attacher == NULL)
			return true;

		const Emitter* base = attacher->getEmitter().get();
		GpuEmissionDesc d = GpuEmissionDesc();
		setV4(d.kindFlowNb, (float)GPU_EMISSION_ATTACHER, base->getFlow(), 0.0f, 0.0f);
		setV4(d.emitterTank, (float)addEmitter(base), -1.0f, (float)addZone(base->getZone().get()), 0.0f);
		setV3(d.zoneLocalPos, base->getZone() ? base->getZone()->getPosition() : Vector3D(), 0.0f);
		emissions.push_back(d);
		emissionTargets.push_back(attacher->getTargetGroup().get());
		return true;
	}

	bool GpuDescriptorSet::addBirthAction(const Action* action)
	{
		return addAction(action, GPU_EMISSION_BIRTH_ACTION);
	}

	bool GpuDescriptorSet::addDeathAction(const Action* action)
	{
		return addAction(action, GPU_EMISSION_DEATH_ACTION);
	}

	bool GpuDescriptorSet::addAction(const Action* action, unsigned int kind)
	{
		if (action == NULL)
			return true;
		if (!action->isActive())
			return true;

		if (const ActionSet* set = dynamic_cast<const ActionSet*>(action))
		{
			for (size_t i = 0; i < set->getNbActions(); ++i)
				if (!addAction(set->getAction(i).get(), kind))
					return false;
			return true;
		}

		const SpawnParticlesAction* spawn = dynamic_cast<const SpawnParticlesAction*>(action);
		if (!spawn)
		{
			hasUnsupportedActions = true;
			return false;
		}
		const Emitter* base = spawn->getEmitter().get();
		if (!spawn->getTargetGroup() || !base || !isSupportedEmitter(base) || !isSupportedZone(base->getZone().get()))
		{
			hasUnsupportedActions = true;
			return false;
		}

		GpuEmissionDesc d = GpuEmissionDesc();
		setV4(d.kindFlowNb, (float)kind, 0.0f, (float)spawn->getMinNb(), (float)spawn->getMaxNb());
		setV4(d.emitterTank, (float)addEmitter(base), (float)base->getMinTank(), (float)addZone(base->getZone().get()), 0.0f);
		setV3(d.zoneLocalPos, base->getZone() ? base->getZone()->getPosition() : Vector3D(), 0.0f);
		emissions.push_back(d);
		emissionTargets.push_back(spawn->getTargetGroup().get());
		return true;
	}

	////////////////////
	// Birth requests //
	////////////////////

	void GpuDescriptorSet::encodeBirthRequest(GpuBirthRequest& out, const Vector3D& position, const Vector3D& velocity, float massHint)
	{
		encodeBirthRequest(out, position, velocity, massHint, GPU_BIRTH_SOURCE_LITERAL);
	}

	void GpuDescriptorSet::encodeBirthRequest(GpuBirthRequest& out, const Vector3D& position, const Vector3D& velocity, float massHint, unsigned int sourceTag)
	{
		setV3(out.posMass, position, massHint);
		float tag = *reinterpret_cast<float*>(&sourceTag);
		setV3(out.velTag, velocity, tag);
	}

	unsigned int GpuDescriptorSet::encodeSourceTag(unsigned int emitterIndex, unsigned int zoneIndex, bool full)
	{
		unsigned int e = (emitterIndex == 0xFFFFFFFFu) ? GPU_BIRTH_NO_EMITTER : (emitterIndex & 0xFFFFu);
		unsigned int z = (zoneIndex == 0xFFFFFFFFu) ? GPU_BIRTH_NO_ZONE : (zoneIndex & 0x7FFFu);
		unsigned int tag = e | (z << 16) | (full ? (1u << 31) : 0u);
		return tag;
	}
}
}
