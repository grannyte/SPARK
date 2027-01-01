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

#ifndef SPK_LATTICELAW_HLSLI
#define SPK_LATTICELAW_HLSLI
// Compiled as HLSL by kernels and as C++ by SPK_LatticeField.h (namespace SPK::LatticeLaw): a particle is the same on both.

/** What a layer of cells is cut down to: a cone that holds the screen. Cos and Sin 0 for all round. */
struct LatticeCone
{
	float ForwardX;
	float ForwardY;
	float ForwardZ;
	float Cos;
	float Sin;
};

/** @brief A well-mixed 32-bit hash (PCG). @param v the value @return its hash */
inline uint latticeHash(uint v)
{
	const uint state = v * 747796405u + 2891336453u;
	const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

/** @brief A 64-bit key in 32 bits; one that fits stays as it is. @param low its low half @param high its high half @return the key */
inline uint latticeFold(uint low, uint high)
{
	return high != 0u ? low ^ latticeHash(high) : low;
}

/** @brief A hash as a number, exact in a float. @param h the hash @return 0 to below 1 */
inline float latticeUnit(uint h)
{
	return float(h >> 8u) * 5.9604644775390625e-8f;
}

/** @brief A cell's key, 24 bits so a float holds it. @param x its place in the lattice @param y @param z @param salt tells layers and fields apart @return the key */
inline uint latticeCellKey(uint x, uint y, uint z, uint salt)
{
	return latticeHash(x ^ latticeHash(y ^ latticeHash(z ^ latticeHash(salt)))) >> 8u;
}

/** @brief A particle's key. @param cellKey its cell's @param index its place in the cell, below 256 @return the key */
inline uint latticeParticleKey(uint cellKey, uint index)
{
	return cellKey * 256u + index;
}

/** @brief One of a particle's draws. @param particleKey the particle's @param slot which draw @return the hash */
inline uint latticeDraw(uint particleKey, uint slot)
{
	return latticeHash(latticeHash(particleKey) ^ (slot * 0x9E3779B9u));
}

/** @brief Whole particles in a cell, the mean's fraction being the share of cells with one more. @param mean per cell @param cellKey the cell's @return the count */
inline uint latticeCount(float mean, uint cellKey)
{
	const float whole = floor(mean);
	return uint(whole) + (latticeUnit(latticeHash(cellKey ^ 0x5BD1E995u)) < mean - whole ? 1u : 0u);
}

/** @brief A particle's place along one axis. @param corner its cell's low corner @param side the cell's width @param draw the particle's for this axis @return the place, in the corner's frame */
inline float latticePlace(float corner, float side, uint draw)
{
	return corner + side * latticeUnit(draw);
}

/** @brief Whether a ball misses the cone. @param cone the cone @param x its centre from the eye @param y @param z @param radius its radius @return true when no part of it is inside */
inline bool latticeOutsideCone(LatticeCone cone, float x, float y, float z, float radius)
{
	const float along = x * cone.ForwardX + y * cone.ForwardY + z * cone.ForwardZ;
	const float across2 = x * x + y * y + z * z - along * along;
	return sqrt(across2 > 0.0f ? across2 : 0.0f) * cone.Cos - along * cone.Sin > radius;
}

/** @brief Whether a ball touches a shell round the eye. @param x its centre from the eye @param y @param z @param radius its radius @param inner the shell's @param outer @return true when it does */
inline bool latticeInShell(float x, float y, float z, float radius, float inner, float outer)
{
	const float distance = sqrt(x * x + y * y + z * z);
	return distance + radius > inner && distance - radius < outer;
}

/** One box of cells of one layer, as the search and a kernel read it. */
struct LatticeBox
{
	float CornerX;		/**< the first cell's low corner from the eye */
	float CornerY;
	float CornerZ;
	float Side;
	uint IndexX;		/**< the first cell's place in the lattice */
	uint IndexY;
	uint IndexZ;
	uint Salt;
	uint CountX;
	uint CountY;
	uint CountZ;
	uint FirstCell;		/**< among the cells of all boxes */
	float VelocityX;
	float VelocityY;
	float VelocityZ;
	float PerCell;
	float Inner;
	float Outer;
};

/** What is the same for all boxes of a frame. */
struct LatticeFrame
{
	LatticeCone Cone;
	float EyeX;			/**< from the frame's origin */
	float EyeY;
	float EyeZ;
	float Clock;
	float Span;
	uint NbBoxes;
	uint NbCells;
};

/** A cell; Count 0 for one that is out of view or empty. */
struct LatticeCell
{
	float CornerX;
	float CornerY;
	float CornerZ;
	uint Key;
	uint Count;
};

/** @brief Works out one cell. @param cone what is in view @param box the cell's box @param place its number in the box @return the cell */
inline LatticeCell latticeCell(LatticeCone cone, LatticeBox box, uint place)
{
	const uint stepX = place % box.CountX;
	const uint stepY = place / box.CountX % box.CountY;
	const uint stepZ = place / (box.CountX * box.CountY);
	LatticeCell cell;
	cell.CornerX = box.CornerX + float(stepX) * box.Side;
	cell.CornerY = box.CornerY + float(stepY) * box.Side;
	cell.CornerZ = box.CornerZ + float(stepZ) * box.Side;
	const float middle = 0.5f * box.Side;
	const float x = cell.CornerX + middle;
	const float y = cell.CornerY + middle;
	const float z = cell.CornerZ + middle;
	const float radius = 0.8660254037844386f * box.Side;
	const bool seen = latticeInShell(x, y, z, radius, box.Inner, box.Outer) && !latticeOutsideCone(cone, x, y, z, radius);
	cell.Key = latticeCellKey(box.IndexX + stepX, box.IndexY + stepY, box.IndexZ + stepZ, box.Salt);
	cell.Count = seen ? latticeCount(box.PerCell, cell.Key) : 0u;
	return cell;
}

#endif
