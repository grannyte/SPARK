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

#ifndef H_SPK_PERIODICLINEARFUNCTIONCONTROLLER
#define H_SPK_PERIODICLINEARFUNCTIONCONTROLLER

namespace SPK
{
	/**
	* @class PeriodicLinearFunctionController
	* @brief A controller generating a sawtooth: a linear function restarting every period
	*
	* value = offset + slope * (t mod period)<br>
	* where t is the time accumulated through updates, in seconds.
	* The value therefore ramps from offset to offset + slope * period, then jumps back.
	*/
	class PeriodicLinearFunctionController : public Controller
	{
	public :

		/**
		* @brief Creates a new periodic linear function controller
		* @param slope : the variation of the value per second
		* @param offset : the value at the start of each period
		* @param period : the period in seconds, strictly positive
		*/
		static Ref<PeriodicLinearFunctionController> create(float slope = 1.0f,float offset = 0.0f,float period = 1.0f);

		void setSlope(float slope);
		float getSlope() const;

		void setOffset(float offset);
		float getOffset() const;

		/**
		* @brief Sets the period of the function
		* A period that is not strictly positive is ignored.
		* @param period : the period in seconds
		*/
		void setPeriod(float period);
		float getPeriod() const;

		/**
		* @brief Gets the value computed by the last update
		* @return the current value of the control
		*/
		float getValue() const;

	public :
		spark_description(PeriodicLinearFunctionController, Controller)
		(
			spk_attribute(float, slope, setSlope, getSlope);
			spk_attribute(float, offset, setOffset, getOffset);
			spk_attribute(float, period, setPeriod, getPeriod);
			spk_control(float, value);
		);

	protected :

		virtual void updateValues(float deltaTime);

	private :

		float slope;
		float offset;
		float period;
		float time;
		float currentValue;

		PeriodicLinearFunctionController(float slope = 1.0f,float offset = 0.0f,float period = 1.0f);
		PeriodicLinearFunctionController(const PeriodicLinearFunctionController& controller);
	};

	inline PeriodicLinearFunctionController::PeriodicLinearFunctionController(float slope,float offset,float period) :
		Controller(),
		slope(slope),
		offset(offset),
		period(1.0f),
		time(0.0f),
		currentValue(offset)
	{
		setPeriod(period);
	}

	// The control's connections belong to the source: a copy starts unconnected
	inline PeriodicLinearFunctionController::PeriodicLinearFunctionController(const PeriodicLinearFunctionController& controller) :
		Controller(controller),
		slope(controller.slope),
		offset(controller.offset),
		period(controller.period),
		time(0.0f),
		currentValue(controller.offset)
	{}

	inline Ref<PeriodicLinearFunctionController> PeriodicLinearFunctionController::create(float slope,float offset,float period)
	{
		return SPK_NEW(PeriodicLinearFunctionController,slope,offset,period);
	}

	inline void PeriodicLinearFunctionController::setSlope(float s)
	{
		slope = s;
	}

	inline float PeriodicLinearFunctionController::getSlope() const
	{
		return slope;
	}

	inline void PeriodicLinearFunctionController::setOffset(float o)
	{
		offset = o;
	}

	inline float PeriodicLinearFunctionController::getOffset() const
	{
		return offset;
	}

	inline void PeriodicLinearFunctionController::setPeriod(float p)
	{
		if (p <= 0.0f)
		{
			SPK_LOG_WARNING("PeriodicLinearFunctionController::setPeriod(float) - The period must be strictly positive, the value is ignored");
			return;
		}
		period = p;
	}

	inline float PeriodicLinearFunctionController::getPeriod() const
	{
		return period;
	}

	inline float PeriodicLinearFunctionController::getValue() const
	{
		return currentValue;
	}

	inline void PeriodicLinearFunctionController::updateValues(float deltaTime)
	{
		time = std::fmod(time + deltaTime,period);
		currentValue = offset + slope * time;
		description::value::set(this,currentValue);
	}
}

#endif
