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

#ifndef H_SPK_PARALLELRANGES
#define H_SPK_PARALLELRANGES

#include <cstddef>
#include <vector>
#include <ppl.h>

namespace SPK
{
	/** @brief How many items one task takes in a walk over emitters or births ; two of them are the least that is split */
	static const size_t PARALLEL_RANGE = 256;

	/**
	* @brief Walks over items in ranges of PARALLEL_RANGE, in parallel once there are two
	* @param nb : the number of items
	* @param walk : called as walk(range,first,last) ; may write what belongs to its own items only
	*/
	template<typename Walk>
	void forEachRange(size_t nb,const Walk& walk)
	{
		const size_t nbRanges = (nb + PARALLEL_RANGE - 1) / PARALLEL_RANGE;
		const auto walkRange = [&](size_t range)
		{
			const size_t first = range * PARALLEL_RANGE;
			walk(range,first,nb - first < PARALLEL_RANGE ? nb : first + PARALLEL_RANGE);
		};
		if (nb < 2 * PARALLEL_RANGE)
			for (size_t range = 0; range < nbRanges; ++range)
				walkRange(range);
		else
			concurrency::parallel_for(size_t(0),nbRanges,walkRange);
	}

	/**
	* @brief Counts something in items, then walks over them knowing what the items before have : the results lie in the order of the items
	* @param nb : the number of items
	* @param count : called as count(first,last), returns a Total ; called once per range
	* @param resize : called as resize(total) between the two walks
	* @param walk : called as walk(first,last,before), with the Total of all items before first
	* @return the Total of all items
	*/
	template<typename Total,typename Count,typename Resize,typename Walk>
	Total forEachRangeCounted(size_t nb,const Count& count,const Resize& resize,const Walk& walk)
	{
		std::vector<Total> before((nb + PARALLEL_RANGE - 1) / PARALLEL_RANGE);
		forEachRange(nb,[&](size_t range,size_t first,size_t last) { before[range] = count(first,last); });
		Total total = Total();
		for (size_t range = 0; range < before.size(); ++range)
		{
			const Total own = before[range];
			before[range] = total;
			total += own;
		}
		resize(static_cast<const Total&>(total));
		forEachRange(nb,[&](size_t range,size_t first,size_t last) { walk(first,last,before[range]); });
		return total;
	}
}

#endif
