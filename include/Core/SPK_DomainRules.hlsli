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

// Which domain holds a point, and what gravity and air do there. Kernels compile it as HLSL and SPK_DomainRules.h as C++, part by part, so no include guard.
// The includer gives the domain* accessors, each of a domain's index. A point is relative to the domain's origin but where said.

#ifdef DOMAIN_RULES_CHOICE
#define DOMAINS_MOST 16u
#define DOMAINS_LISTED 32u

// Distance from a band's axis, minus that of its origin: only origin-sized terms are rounded, however far the axis is.
float domainBandOffset(uint i, float3 r)
{
    float y = dot(r, domainAxis(i));
    float x = dot(r, domainRadial(i));
    float3 w = r - domainAxis(i) * y - domainRadial(i) * x;
    float w2 = dot(w, w);
    float s = domainOriginRadius(i) + x;
    return s > 0.0f ? x + w2 / (s + sqrt(s * s + w2)) : sqrt(s * s + w2) - domainOriginRadius(i);
}

bool domainBandHolds(uint i, float3 r)
{
    float y = dot(r, domainAxis(i));
    if (!(y > domainLow(i) && y < domainHigh(i)))
        return false;
    float offset = domainBandOffset(i, r);
    return offset >= domainInner(i) && offset < domainOuter(i);
}

// p is in the space of the origins. The first band holding it, else the smallest sphere; -1 when none does.
int domainHolding(float3 p, uint nb)
{
    int chosen = -1;
    float best = -1.0f;
    for (uint i = 0u; i < nb && i < DOMAINS_MOST; ++i)
    {
        float3 r = p - domainOrigin(i);
        if (domainIsBand(i))
        {
            if (!domainBandHolds(i, r))
                continue;
            chosen = int(i);
            break;
        }
        if (dot(r, r) > domainRadiusSq(i))
            continue;
        if (best >= 0.0f && domainRadiusSq(i) >= best)
            continue;
        best = domainRadiusSq(i);
        chosen = int(i);
    }
    return chosen;
}
#endif

#ifdef DOMAIN_RULES_MOTION
#define DOMAIN_TAG_NONE 0.0f
#define DOMAIN_TAG_OUTSIDE 1.0f

struct DomainStep
{
    float3 velocity;
    float tag;
};

// How fast a domain's frame moves past a point of the space the origins are in.
float3 domainMotionAt(uint i, float3 p)
{
    return domainMotion(i) + cross(domainSpin(i), p - domainOrigin(i));
}

int domainTagged(float tag, uint nbListed)
{
    for (uint i = 0u; i < nbListed && i < DOMAINS_LISTED; ++i)
    {
        if (domainTag(i) == tag)
            return int(i);
    }
    return -1;
}

// turn is an axis times an angle.
float3 domainTurned(float3 v, float3 turn)
{
    float a2 = dot(turn, turn);
    float a = sqrt(a2);
    bool wide = a > 1.0e-2f;
    float s = wide ? sin(a) / a : 1.0f - a2 / 6.0f;
    float c = wide ? (1.0f - cos(a)) / a2 : 0.5f - a2 / 24.0f;
    float3 w = cross(turn, v);
    return v + w * s + cross(turn, w) * c;
}

// A velocity is one in the frame of the domain holding its particle: it turns with that frame, and is taken into the next one where they part.
// Whence a particle comes is not known on its first step, nor once its domain is no longer listed: it keeps its velocity then.
DomainStep domainFollowed(float3 p, float3 v, float tag, int holding, uint nbListed)
{
    DomainStep now;
    now.tag = holding < 0 ? DOMAIN_TAG_OUTSIDE : domainTag(uint(holding));
    now.velocity = v;
    if (tag == DOMAIN_TAG_NONE)
        return now;
    int from = tag == now.tag ? holding : domainTagged(tag, nbListed);
    if (from >= 0)
        now.velocity = domainTurned(v, domainTurn(uint(from)));
    if (tag != now.tag && (from >= 0 || tag == DOMAIN_TAG_OUTSIDE))
    {
        float3 left = float3(0.0f, 0.0f, 0.0f);
        float3 entered = float3(0.0f, 0.0f, 0.0f);
        if (from >= 0)
            left = domainMotionAt(uint(from), p);
        if (holding >= 0)
            entered = domainMotionAt(uint(holding), p);
        now.velocity = now.velocity + (left - entered);
    }
    return now;
}
#endif

#ifdef DOMAIN_RULES_FORCES
// strength / r^2 towards the origin; within coreRadius it goes down to zero at the origin, as in an even ball.
float3 domainPull(uint i, float3 r)
{
    float core = domainCoreRadius(i);
    if (!(core > 0.0f))
        return float3(0.0f, 0.0f, 0.0f);
    float d = max(sqrt(dot(r, r)), core);
    return r * (-(domainStrength(i) / d / d) / d);
}

// An exponential over a ball, or over a spheroid flattened along the axis; none above airTop.
float domainAir(uint i, float3 r)
{
    float surface = domainAirDensity(i);
    if (!(surface > 0.0f))
        return 0.0f;
    float d = sqrt(dot(r, r));
    float base = domainAirRadius(i);
    float polar = domainPolarRadius(i);
    float level = d;
    if (polar > 0.0f && d > 0.0f)
    {
        float y = dot(r, domainAxis(i));
        float q = polar / base;
        float t = sqrt(q * q * d * d + (1.0f - q * q) * y * y);
        level = base + d * ((t - polar) / t);
    }
    if (level > domainAirTop(i))
        return 0.0f;
    // Deep under the base it would overflow; densityCap holds long before.
    return min(surface * exp(min((base - level) / domainScaleHeight(i), 60.0f)), domainDensityCap(i));
}

// The velocity after dt under both, in closed form: no dt turns a velocity round by drag, and the fall ends at its limit speed.
float3 domainVelocity(uint i, float3 r, float3 v, float gravity, float drag, float lift, float dt)
{
    float air = domainAir(i, r);
    float rate = drag * air;
    float x = rate * dt;
    float kept = exp(-x);
    float pushed = x > 1.0e-3f ? (1.0f - kept) / rate : dt * (1.0f - 0.5f * x);
    return v * kept + domainPull(i, r) * (gravity / (1.0f + lift * air) * pushed);
}
#endif
