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

#ifndef H_SPK_SINECONTROLLER
#define H_SPK_SINECONTROLLER

namespace SPK
{
	/**
	* @class SineController
	* @brief A controller generating a sine wave
	*
	* value = offset + amplitude * sin(2 * PI * (t / period + phase))<br>
	* where t is the time accumulated through updates, in seconds, and phase is
	* expressed as a fraction of the period (0.25 starts a quarter period ahead).
	*/
	class SineController : public Controller
	{
	public :

		/**
		* @brief Creates a new sine controller
		* @param amplitude : the amplitude of the wave
		* @param period : the period of the wave in seconds, strictly positive
		* @param phase : the phase as a fraction of the period
		* @param offset : the value around which the wave oscillates
		*/
		static Ref<SineController> create(float amplitude = 1.0f,float period = 1.0f,float phase = 0.0f,float offset = 0.0f);

		void setAmplitude(float amplitude);
		float getAmplitude() const;

		/**
		* @brief Sets the period of the wave
		* A period that is not strictly positive is ignored.
		* @param period : the period in seconds
		*/
		void setPeriod(float period);
		float getPeriod() const;

		void setPhase(float phase);
		float getPhase() const;

		void setOffset(float offset);
		float getOffset() const;

		/**
		* @brief Gets the value computed by the last update
		* @return the current value of the control
		*/
		float getValue() const;

	public :
		spark_description(SineController, Controller)
		(
			spk_attribute(float, amplitude, setAmplitude, getAmplitude);
			spk_attribute(float, period, setPeriod, getPeriod);
			spk_attribute(float, phase, setPhase, getPhase);
			spk_attribute(float, offset, setOffset, getOffset);
			spk_control(float, value);
		);

	protected :

		virtual void updateValues(float deltaTime);

	private :

		float amplitude;
		float period;
		float phase;
		float offset;
		float time;
		float currentValue;

		SineController(float amplitude = 1.0f,float period = 1.0f,float phase = 0.0f,float offset = 0.0f);
		SineController(const SineController& controller);
	};

	inline SineController::SineController(float amplitude,float period,float phase,float offset) :
		Controller(),
		amplitude(amplitude),
		period(1.0f),
		phase(phase),
		offset(offset),
		time(0.0f),
		currentValue(0.0f)
	{
		setPeriod(period);
	}

	// The control's connections belong to the source: a copy starts unconnected
	inline SineController::SineController(const SineController& controller) :
		Controller(controller),
		amplitude(controller.amplitude),
		period(controller.period),
		phase(controller.phase),
		offset(controller.offset),
		time(0.0f),
		currentValue(0.0f)
	{}

	inline Ref<SineController> SineController::create(float amplitude,float period,float phase,float offset)
	{
		return SPK_NEW(SineController,amplitude,period,phase,offset);
	}

	inline void SineController::setAmplitude(float a)
	{
		amplitude = a;
	}

	inline float SineController::getAmplitude() const
	{
		return amplitude;
	}

	inline void SineController::setPeriod(float p)
	{
		if (p <= 0.0f)
		{
			SPK_LOG_WARNING("SineController::setPeriod(float) - The period must be strictly positive, the value is ignored");
			return;
		}
		period = p;
	}

	inline float SineController::getPeriod() const
	{
		return period;
	}

	inline void SineController::setPhase(float p)
	{
		phase = p;
	}

	inline float SineController::getPhase() const
	{
		return phase;
	}

	inline void SineController::setOffset(float o)
	{
		offset = o;
	}

	inline float SineController::getOffset() const
	{
		return offset;
	}

	inline float SineController::getValue() const
	{
		return currentValue;
	}

	inline void SineController::updateValues(float deltaTime)
	{
		static const float TWO_PI = 6.28318530718f;
		time = std::fmod(time + deltaTime,period);
		currentValue = offset + amplitude * std::sin(TWO_PI * (time / period + phase));
		description::value::set(this,currentValue);
	}
}

#endif
