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

#ifndef H_SPK_PARTICLEFIELD
#define H_SPK_PARTICLEFIELD

#include <cstdint>

#include "Core/SPK_DEF.h"
#include "Core/SPK_Object.h"
#include "Core/SPK_Vector3D.h"

namespace SPK
{
	/** @brief From where a field is seen, in the field's own frame. In double: a frame may be far larger than what is seen of it. */
	struct FieldView
	{
		double eye[3] = { 0.0, 0.0, 0.0 };
		double forward[3] = { 0.0, 0.0, 1.0 };		/**< @brief unit look direction */
		double halfAngle = 3.1415926535897932;		/**< @brief of a cone round forward holding the whole screen, radians; pi for all round */
	};

	/** @brief What one frame of a field is worked out for; prepare() takes it and nothing changes it until the next one */
	struct FieldFrame
	{
		double clock = 0.0;
		double span = 0.0;							/**< @brief seconds since the last frame that was shown; 0 for the first and after a jump */
		FieldView view;
		double origin[3] = { 0.0, 0.0, 0.0 };		/**< @brief what positions are handed over relative to */
	};

	/** @brief Where a field writes its particles: arrays of getNbParticles() + getNbEnded() each */
	struct FieldParticles
	{
		Vector3D* positions;		/**< @brief relative to the frame's origin */
		Vector3D* velocities;
		float* ages;
		float* lifeTimes;
		float* energies;			/**< @brief from 1 at birth to 0 at the end, 1 for a particle without an end */
		std::uint64_t* keys;		/**< @brief the particle's own, the same in every frame, view and run */
	};

	/**
	* @brief The particles of a group that are worked out from a clock instead of being born, stepped and stored
	*
	* A field is a source of particles for its group, not an emitter: for each frame it says which there are and where. Every frame is whole by
	* itself, so the same settings, clock and view always give the same particles. What the view cannot show may be left out.<br>
	* Derive from it, register the class with the Factory, and it can be used from XML like any other object.<br>
	* <br>
	* A frame is prepare(), every search(i) once in any order and on any threads, gather(), then fill() or a kernel doing the same, then endFrame().<br>
	* <br>
	* A modifier that only works step by step (Friction, Vortex, PointMass, RandomForce, Collider, Obstacle) is skipped with a warning, as nothing
	* is stepped: use an ordinary group for those.<br>
	* With many particles the group calls its interpolators' init() for several at once, each for a particle of its own.<br>
	* Birth and death actions run only for particles the view shows. They depend on the camera, so they must stay visual.
	*/
	class SPK_PREFIX ParticleField : public SPKObject
	{
	public :

		virtual ~ParticleField() {}

		//////////
		// Seed //
		//////////

		void setSeed(unsigned int seed);
		unsigned int getSeed() const;

		/**
		* @brief Sets what every key of this field starts from, where 32 bits are too few to tell fields apart; not saved
		* @param key : the key
		*/
		void setKey(std::uint64_t key);

		/** @brief Gets the key set by setKey, or else the seed */
		std::uint64_t getKey() const;

		///////////
		// Clock //
		///////////

		/**
		* @brief Sets the clock of the next frame; from then on steps no longer move it
		* @param seconds : the clock
		* @param jump : true when the time in between did not pass, so that its births and ends are not reported; going back always is a jump
		*/
		void setClock(double seconds,bool jump = false);

		/** @brief Lets the group's steps move the clock on from where it is, as before setClock */
		void releaseClock();
		double getClock() const;

		/**
		* @brief Moves the clock by a step, unless setClock sets it
		* @param deltaTime : the step
		*/
		void advance(float deltaTime);

		//////////
		// View //
		//////////

		/**
		* @brief Sets the view of the next frame; from then on the camera's is ignored
		* @param view : the view
		*/
		void setView(const FieldView& view);

		/**
		* @brief Sets the view of the next frame from the camera; does nothing while setView's is in use
		* @param view : the camera's view
		*/
		void setCameraView(const FieldView& view);

		/** @brief Goes back to the camera's view */
		void releaseView();
		const FieldView& getView() const;

		/**
		* @brief Sets what the next frame's positions are relative to, so that they fit a float far from 0
		* @param x : the place of the group in the field's frame
		* @param y : as x
		* @param z : as x
		*/
		void setOrigin(double x,double y,double z);

		///////////
		// Frame //
		///////////

		/**
		* @brief Tells who runs the frame
		* @param driven : true when the owner sets clock and view and calls prepare(), search() and gather() itself before the group is updated
		*/
		void setDrivenByOwner(bool driven);
		bool isDrivenByOwner() const;

		/** @brief Takes the clock and view for the frame and splits its work; the only call that changes the number and meaning of ranges */
		void prepare();

		/** @brief Gets the number of ranges prepare() made */
		virtual size_t getNbRanges() const = 0;

		/**
		* @brief Works out one range; writes nothing another range reads or writes
		* @param range : the range, below getNbRanges()
		*/
		virtual void search(size_t range) = 0;

		/** @brief Joins what the ranges found, in the order of the ranges */
		virtual void gather() = 0;

		/** @brief Every search() in parallel, then gather() */
		void find();

		/** @brief Gets the most particles the prepared frame can have, those that ended included; known before the search, for a kernel's buffers */
		virtual size_t getBound() const = 0;

		/** @brief Gets how many there are, after gather() */
		virtual size_t getNbParticles() const = 0;

		/** @brief Gets how many ended within the frame's span, after gather() */
		virtual size_t getNbEnded() const { return 0; }

		/**
		* @brief Writes every particle, those that ended last and with energy 0
		* @param particles : where to
		*/
		virtual void fill(const FieldParticles& particles) const = 0;

		/** @brief Tells the field that the prepared frame is in use, so that its births and ends are not reported again */
		void endFrame();

		/** @brief Gets the frame prepare() took */
		const FieldFrame& getFrame() const;

		/** @brief Tells whether endFrame() was called since the last prepare() */
		bool isFrameEnded() const;

		/** @brief Tells whether its particles are born and so have an age; without, modifiers that work from the birth are skipped */
		virtual bool hasBirths() const = 0;

		/** @brief Tells whether something may still come, not whether something shows now */
		virtual bool isAlive() const { return true; }

	public :
		spark_description(ParticleField, SPKObject)
		(
			spk_attribute(unsigned int, seed, setSeed, getSeed);
		);

	protected :

		ParticleField();

		/** @brief Copies the settings and the clock's value; a copy has no owner, so its group's steps and the camera drive it */
		ParticleField(const ParticleField& field);

		/** @brief Splits the work of the frame in getFrame() */
		virtual void plan() = 0;

	private :

		unsigned int seed;
		std::uint64_t key;
		bool ownKey;
		double clock;
		double shownClock;
		bool ownClock;
		unsigned int jumps;
		unsigned int preparedJumps;
		unsigned int shownJumps;
		FieldView view;
		bool ownView;
		double origin[3];
		bool driven;
		FieldFrame frame;
		bool frameEnded;
	};
}

#endif
