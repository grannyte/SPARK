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

// When a trail source bears, how births link and what a piece is. Kernels compile it as HLSL and SPK_IRR_TrailData.cpp as C++, part by part, so no include guard.
// The includer gives links, nextOf, heads, rows, the trail* accessors and the TRAIL_* macros.

#ifdef TRAIL_RULES_SOURCE
#define TRAIL_BEARS_NOTHING 0u
#define TRAIL_BEARS         1u
#define TRAIL_BEARS_LAST    2u

// At most one birth a tick: the first of a source that starts, one when its flow is due, the last of one that stopped.
uint trailSourceStep(bool on, bool wasOn, bool due)
{
    uint bears = TRAIL_BEARS_NOTHING;
    if (on && (due || !wasOn))
        bears = TRAIL_BEARS;
    else if (!on && wasOn)
        bears = TRAIL_BEARS_LAST;
    return bears;
}
#endif

#ifdef TRAIL_RULES_LINK
// s. Due at one moment, two summed ages could round the newer one out first.
#define TRAIL_DEATH_MARGIN 1.0e-3f

// Links the particle in `slot`, born this tick of the source in row emitterRow - 1, 0 for none. Returns the life it gets.
float trailLink(uint slot, uint emitterRow, float life)
{
    GpuTrailLink link = TRAIL_ZERO(GpuTrailLink);
    link.size = 1.0f;
    link.strength = 1.0f;
    link.born = TrailClock;
    if (emitterRow != 0u)
    {
        uint row = emitterRow - 1u;
        link.uid = rows[row].uid;
        link.row = row;
        link.size = rows[row].size;
        link.strength = rows[row].strength;
        life *= rows[row].life;

        uint head;
        TRAIL_EXCHANGE(heads[row], slot + 1u, head);
        if (head != 0u && head != slot + 1u)
        {
            uint prev = head - 1u;
            // Age 0 is a slot reused by another birth of this tick, whose link is not written yet.
            if (trailAlive(prev) && trailAge(prev) > 0.0f && links[prev].uid == link.uid)
            {
                link.prev = head;
                nextOf[prev] = slot + 1u;
                // The oldest must go first, or a trail opens in its middle when the lives differ.
                life = max(life, trailLife(prev) - trailAge(prev) + TRAIL_DEATH_MARGIN);
            }
        }
    }
    links[slot] = link;
    return life;
}
#endif

#ifdef TRAIL_RULES_PIECES
#define SPARK_TRAIL_STARTS  1u
#define SPARK_TRAIL_ENDS    2u
#define SPARK_TRAIL_HELD    4u

struct TrailPoint
{
    float3 position;
    float share;        // of its life, 0..1
    float age;
    float halfWidth;
    float strength;
    uint color;
};

// What GpuTrailRecord is written from, and the box of its curve.
struct TrailPiece
{
    TrailPoint a;       // the older end
    TrailPoint b;
    float3 tangentA;
    float3 tangentB;
    float3 low;
    float3 high;
    float2 born;
    float seed;
    uint flags;
};

TrailPoint trailPointOf(uint slot)
{
    TrailPoint o;
    o.position = trailPosition(slot);
    o.share = saturate(1.0f - trailEnergy(slot));
    o.age = trailAge(slot);
    o.halfWidth = TRAIL_RADIUS * trailScale(slot) * links[slot].size;
    o.strength = links[slot].strength;
    o.color = trailColor(slot);
    return o;
}

// The source itself, as a particle born there now would look.
TrailPoint trailPointHeld(uint row)
{
    TrailPoint o;
    float scale;
    o.position = trailRowPosition(row);
    o.share = 0.0f;
    o.age = 0.0f;
    trailHeldLook(row, o.color, scale);
    o.halfWidth = TRAIL_RADIUS * scale * rows[row].size;
    o.strength = rows[row].strength;
    return o;
}

bool trailWithin(float3 a, float3 b)
{
    float3 d = b - a;
    return MaxPieceLength <= 0.0f || dot(d, d) <= MaxPieceLength * MaxPieceLength;
}

// The two links of a pair must name each other, and the later birth be the younger: a reused slot fails one of them.
bool trailJoined(uint older, uint newer, uint uid)
{
    return links[newer].uid == uid && links[older].uid == uid && links[newer].prev == older + 1u
        && trailAlive(newer) && trailAlive(older)
        && trailAge(newer) <= trailAge(older)
        && trailWithin(trailPosition(older), trailPosition(newer));
}

// What follows a particle: 0 nothing, 1 the particle in `slot`, 2 the source.
uint trailFollower(uint older, uint uid, TRAIL_OUT(uint) slot)
{
    uint result = 0u;
    uint next = nextOf[older];
    slot = 0u;
    if (next != 0u && next != older + 1u && trailJoined(older, next - 1u, uid))
    {
        slot = next - 1u;
        result = 1u;
    }
    else
    {
        uint row = links[older].row;
        if (heads[row] == older + 1u && rows[row].uid == uid && trailWithin(trailPosition(older), trailRowPosition(row)))
            result = 2u;
    }
    return result;
}

float3 trailPerSecond(TrailPoint older, TrailPoint newer)
{
    return (newer.position - older.position) / max(older.age - newer.age, 1.0e-4f);
}

// The piece from a living, linked particle to what follows it. Returns false for none.
bool trailPiece(uint slot, TRAIL_OUT(TrailPiece) piece)
{
    piece = TRAIL_ZERO(TrailPiece);
    uint uid = links[slot].uid;
    uint newerSlot;
    uint kind = trailFollower(slot, uid, newerSlot);
    if (kind == 0u)
        return false;

    TrailPoint a = trailPointOf(slot);
    TrailPoint b;
    if (kind == 1u)
        b = trailPointOf(newerSlot);
    else
        b = trailPointHeld(links[slot].row);
    float seconds = a.age - b.age;
    if (seconds <= 0.0f)
        return false;

    // The curve's velocity at a joint comes from the same three points in both pieces that meet there.
    float3 along = trailPerSecond(a, b);
    float3 atA = along;
    float3 atB = along;
    uint flags = 0u;
    if (kind == 2u)
        flags = SPARK_TRAIL_HELD;
    uint prev = links[slot].prev;
    if (prev != 0u && prev != slot + 1u && trailJoined(prev - 1u, slot, uid))
        atA = trailPerSecond(trailPointOf(prev - 1u), b);
    else
        flags |= SPARK_TRAIL_STARTS;
    if (kind == 1u)
    {
        uint afterSlot;
        uint after = trailFollower(newerSlot, uid, afterSlot);
        if (after == 1u)
            atB = trailPerSecond(a, trailPointOf(afterSlot));
        else if (after == 2u)
        {
            atB = trailPerSecond(a, trailPointHeld(links[newerSlot].row));
            // Born this tick, it is still where the source is.
            if (b.age <= 0.0f)
                flags |= SPARK_TRAIL_HELD;
        }
        else
            flags |= SPARK_TRAIL_ENDS;
    }
    piece.a = a;
    piece.b = b;
    piece.tangentA = atA * seconds;
    piece.tangentB = atB * seconds;
    piece.born = float2(links[slot].born, links[slot].born + seconds);
    piece.seed = (float) (pcgHash(uid) >> 8) / 16777216.0f;
    piece.flags = flags;

    // The curve stays inside the hull of its ends and their control points.
    float3 controlA = a.position + piece.tangentA / 3.0f;
    float3 controlB = b.position - piece.tangentB / 3.0f;
    float margin = max(a.halfWidth, b.halfWidth);
    piece.low = min(min(a.position, b.position), min(controlA, controlB)) - margin;
    piece.high = max(max(a.position, b.position), max(controlA, controlB)) + margin;
    return true;
}
#endif
