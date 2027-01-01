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

#ifndef H_SPK_SHADERTYPES
#define H_SPK_SHADERTYPES

#include <cmath>

namespace SPK
{
/** @brief What a text compiled both as HLSL and as C++ needs of HLSL ; for source files, no header opens it */
namespace HLSL
{
	using std::sqrt;
	using std::exp;
	using std::sin;
	using std::cos;

	typedef unsigned int uint;
	struct float2
	{
		float x, y;
		float2() : x(0.0f), y(0.0f) {}
		float2(float x,float y) : x(x), y(y) {}
	};
	struct float3
	{
		float x, y, z;
		float3() : x(0.0f), y(0.0f), z(0.0f) {}
		float3(float x,float y,float z) : x(x), y(y), z(z) {}
	};
	inline float3 operator+(const float3& a,const float3& b) { return float3(a.x + b.x,a.y + b.y,a.z + b.z); }
	inline float3 operator-(const float3& a,const float3& b) { return float3(a.x - b.x,a.y - b.y,a.z - b.z); }
	inline float3 operator+(const float3& a,float b) { return float3(a.x + b,a.y + b,a.z + b); }
	inline float3 operator-(const float3& a,float b) { return float3(a.x - b,a.y - b,a.z - b); }
	inline float3 operator*(const float3& a,float b) { return float3(a.x * b,a.y * b,a.z * b); }
	inline float3 operator/(const float3& a,float b) { return float3(a.x / b,a.y / b,a.z / b); }
	inline float max(float a,float b) { return a > b ? a : b; }
	inline float min(float a,float b) { return a < b ? a : b; }
	inline float3 max(const float3& a,const float3& b) { return float3(max(a.x,b.x),max(a.y,b.y),max(a.z,b.z)); }
	inline float3 min(const float3& a,const float3& b) { return float3(min(a.x,b.x),min(a.y,b.y),min(a.z,b.z)); }
	inline float dot(const float3& a,const float3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline float3 cross(const float3& a,const float3& b) { return float3(a.y * b.z - a.z * b.y,a.z * b.x - a.x * b.z,a.x * b.y - a.y * b.x); }
	inline float saturate(float a) { return min(max(a,0.0f),1.0f); }
}
}

#endif
