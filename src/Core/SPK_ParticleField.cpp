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

#include <algorithm>
#include <ppl.h>

#include <SPARK_Core.h>

namespace SPK
{
	ParticleField::ParticleField() :
		SPKObject(SHARE_POLICY_FALSE),
		seed(0),
		key(0),
		ownKey(false),
		clock(0.0),
		shownClock(0.0),
		ownClock(false),
		jumps(1),
		preparedJumps(0),
		shownJumps(0),
		ownView(false),
		driven(false),
		frameEnded(false)
	{
		setOrigin(0.0,0.0,0.0);
	}

	ParticleField::ParticleField(const ParticleField& field) :
		SPKObject(field),
		seed(field.seed),
		key(field.key),
		ownKey(field.ownKey),
		clock(field.clock),
		shownClock(field.clock),
		ownClock(false),
		jumps(1),
		preparedJumps(0),
		shownJumps(0),
		view(field.view),
		ownView(false),
		driven(false),
		frameEnded(false)
	{
		setOrigin(field.origin[0],field.origin[1],field.origin[2]);
	}

	void ParticleField::setSeed(unsigned int seed)
	{
		this->seed = seed;
	}

	unsigned int ParticleField::getSeed() const
	{
		return seed;
	}

	void ParticleField::setKey(std::uint64_t key)
	{
		this->key = key;
		ownKey = true;
	}

	std::uint64_t ParticleField::getKey() const
	{
		return ownKey ? key : seed;
	}

	void ParticleField::setClock(double seconds,bool jump)
	{
		if (jump || seconds < clock)
			++jumps;
		clock = seconds;
		ownClock = true;
	}

	void ParticleField::releaseClock()
	{
		ownClock = false;
	}

	double ParticleField::getClock() const
	{
		return clock;
	}

	void ParticleField::advance(float deltaTime)
	{
		if (!ownClock)
			clock += deltaTime;
	}

	void ParticleField::setView(const FieldView& view)
	{
		this->view = view;
		ownView = true;
	}

	void ParticleField::setCameraView(const FieldView& view)
	{
		if (!ownView)
			this->view = view;
	}

	void ParticleField::releaseView()
	{
		ownView = false;
	}

	const FieldView& ParticleField::getView() const
	{
		return view;
	}

	void ParticleField::setOrigin(double x,double y,double z)
	{
		origin[0] = x;
		origin[1] = y;
		origin[2] = z;
	}

	void ParticleField::setDrivenByOwner(bool driven)
	{
		this->driven = driven;
	}

	bool ParticleField::isDrivenByOwner() const
	{
		return driven;
	}

	void ParticleField::prepare()
	{
		frame.clock = clock;
		frame.span = jumps != shownJumps ? 0.0 : clock - shownClock;
		preparedJumps = jumps;
		frame.view = view;
		std::copy(origin,origin + 3,frame.origin);
		frameEnded = false;
		plan();
	}

	void ParticleField::find()
	{
		const size_t nb = getNbRanges();
		if (nb > 1)
			Concurrency::parallel_for((size_t)0,nb,[this](size_t range) { search(range); });
		else if (nb == 1)
			search(0);
		gather();
	}

	void ParticleField::endFrame()
	{
		if (frameEnded)
			return;
		frameEnded = true;
		shownClock = frame.clock;
		shownJumps = preparedJumps;
	}

	const FieldFrame& ParticleField::getFrame() const
	{
		return frame;
	}

	bool ParticleField::isFrameEnded() const
	{
		return frameEnded;
	}
}
