//////////////////////////////////////////////////////////////////////////////////
// SPARK particle engine														//
// Copyright (C) 2008-2013 :                                                    //
//  - Julien Fryer - julienfryer@gmail.com				                        //
//  - Thibault Lescoat - info-tibo@orange.fr                                    //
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

#ifndef H_SPK_LINEARFUNCTIONCONTROLLER
#define H_SPK_LINEARFUNCTIONCONTROLLER

namespace SPK
{
	/**
	* @class LinearFunctionController
	* @brief A controller generating a linear function of time
	*
	* value = offset + slope * t<br>
	* where t is the time accumulated through updates, in seconds.
	* See PeriodicLinearFunctionController for a function that restarts periodically.
	*/
	class LinearFunctionController : public Controller
	{
	public :

		/**
		* @brief Creates a new linear function controller
		* @param slope : the variation of the value per second
		* @param offset : the value at t = 0
		*/
		static Ref<LinearFunctionController> create(float slope = 1.0f,float offset = 0.0f);

		void setSlope(float slope);
		float getSlope() const;

		void setOffset(float offset);
		float getOffset() const;

		/**
		* @brief Gets the value computed by the last update
		* @return the current value of the control
		*/
		float getValue() const;

	public :
		spark_description(LinearFunctionController, Controller)
		(
			spk_attribute(float, slope, setSlope, getSlope);
			spk_attribute(float, offset, setOffset, getOffset);
			spk_control(float, value);
		);

	protected :

		virtual void updateValues(float deltaTime);

	private :

		float slope;
		float offset;
		float time;
		float currentValue;

		LinearFunctionController(float slope = 1.0f,float offset = 0.0f);
		LinearFunctionController(const LinearFunctionController& controller);
	};

	inline LinearFunctionController::LinearFunctionController(float slope,float offset) :
		Controller(),
		slope(slope),
		offset(offset),
		time(0.0f),
		currentValue(offset)
	{}

	// The control's connections belong to the source: a copy starts unconnected
	inline LinearFunctionController::LinearFunctionController(const LinearFunctionController& controller) :
		Controller(controller),
		slope(controller.slope),
		offset(controller.offset),
		time(0.0f),
		currentValue(controller.offset)
	{}

	inline Ref<LinearFunctionController> LinearFunctionController::create(float slope,float offset)
	{
		return SPK_NEW(LinearFunctionController,slope,offset);
	}

	inline void LinearFunctionController::setSlope(float s)
	{
		slope = s;
	}

	inline float LinearFunctionController::getSlope() const
	{
		return slope;
	}

	inline void LinearFunctionController::setOffset(float o)
	{
		offset = o;
	}

	inline float LinearFunctionController::getOffset() const
	{
		return offset;
	}

	inline float LinearFunctionController::getValue() const
	{
		return currentValue;
	}

	inline void LinearFunctionController::updateValues(float deltaTime)
	{
		time += deltaTime;
		currentValue = offset + slope * time;
		description::value::set(this,currentValue);
	}
}

#endif
