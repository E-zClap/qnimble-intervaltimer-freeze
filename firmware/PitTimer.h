/*
PitTimer -- a project-local periodic-interrupt timer for the qNimble Quarto.

This is a copy of the Teensy core's IntervalTimer (cores/imxrt/IntervalTimer.{h,cpp}) with ONE
behavioural fix, kept inside the project so it is version-controlled and survives core
reinstalls/updates (we do not edit the vendored core).

The fix is in the interrupt handler (PitTimer.cpp): the PIT channel flag (TFLG) is cleared
whenever a channel fires, regardless of whether a callback is registered. The core's handler only
cleared TFLG when a callback was set; combined with end() clearing the callback before disabling
the channel, a timer rollover in that window left a fired channel's flag set and never cleared, so
the shared PIT interrupt re-fired forever (an interrupt storm) and wedged the board. This was the
root cause of the start_laser_sweep / stop_laser_sweep USB-wedge (confirmed on the bench: the
unfixed timer wedged on pure end()/begin() churn within thousands of calls; this version survived
170,000+ with zero wedges).

IMPORTANT: the 4 PIT channels share a single interrupt vector (IRQ_PIT). Whichever timer class
installs its handler last owns that vector. So EVERY timer in this project must use PitTimer (not
the core IntervalTimer); otherwise the two handlers fight over IRQ_PIT and one set of timers stops
firing. The API mirrors IntervalTimer exactly, so it is a drop-in replacement.

Author: based on PJRC's IntervalTimer (Teensyduino), with the TFLG-clear fix.
*/

#ifndef PITTIMER_H
#define PITTIMER_H

#include <stddef.h>
#include "imxrt.h"
#include "Arduino.h"
#ifdef ARDUINO_QUARTO
	#ifdef QUARTO_PROTOTYPE
		#define PITTIMER_CLOCK_FREQ 24000000
	#else
		#define PITTIMER_CLOCK_FREQ 66000000
	#endif
#else
	#define PITTIMER_CLOCK_FREQ 24000000
#endif

class PitTimer {
private:
	static const uint32_t MAX_PERIOD = UINT32_MAX / (PITTIMER_CLOCK_FREQ / 1000000);
public:
	constexpr PitTimer() {
	}
	~PitTimer() {
		end();
	}
	// Start the hardware timer and begin calling the function. Interval in microseconds.
	// Returns true if successful, false if all hardware timers are already in use.
	bool begin(void (*funct)(), unsigned int microseconds) {
		if (microseconds == 0 || microseconds > MAX_PERIOD) return false;
		uint32_t cycles = (PITTIMER_CLOCK_FREQ / 1000000) * microseconds - 1;
		if (cycles < 17) return false;
		return beginCycles(funct, cycles);
	}
	bool begin(void (*funct)(), int microseconds) {
		if (microseconds < 0) return false;
		return begin(funct, (unsigned int)microseconds);
	}
	bool begin(void (*funct)(), unsigned long microseconds) {
		return begin(funct, (unsigned int)microseconds);
	}
	bool begin(void (*funct)(), long microseconds) {
		return begin(funct, (int)microseconds);
	}
	bool begin(void (*funct)(), float microseconds) {
		if (microseconds <= 0 || microseconds > MAX_PERIOD) return false;
		uint32_t cycles = (float)(PITTIMER_CLOCK_FREQ / 1000000) * microseconds - 0.5f;
		if (cycles < 17) return false;
		return beginCycles(funct, cycles);
	}
	bool begin(void (*funct)(), double microseconds) {
		return begin(funct, (float)microseconds);
	}
	// Change the timer's interval. The current interval completes as previously configured, then
	// the next interval begins with the new setting. Only writes LDVAL -- no NVIC churn.
	void update(unsigned int microseconds) {
		if (microseconds == 0 || microseconds > MAX_PERIOD) return;
		uint32_t cycles = (PITTIMER_CLOCK_FREQ / 1000000) * microseconds - 1;
		if (cycles < 17) return;
		if (channel) channel->LDVAL = cycles;
	}
	void update(int microseconds) {
		if (microseconds < 0) return;
		return update((unsigned int)microseconds);
	}
	void update(unsigned long microseconds) {
		return update((unsigned int)microseconds);
	}
	void update(long microseconds) {
		return update((int)microseconds);
	}
	void update(float microseconds) {
		if (microseconds <= 0 || microseconds > MAX_PERIOD) return;
		uint32_t cycles = (float)(PITTIMER_CLOCK_FREQ / 1000000) * microseconds - 0.5f;
		if (cycles < 17) return;
		if (channel) channel->LDVAL = cycles;
	}
	void update(double microseconds) {
		return update((float)microseconds);
	}
	// Stop calling the function. The hardware timer resource becomes available again.
	void end();
	// Set the interrupt priority (0 highest .. 255 lowest; most interrupts default to 128).
	void priority(uint8_t n) {
		nvic_priority = n;
		if (channel) {
			int index = channel - IMXRT_PIT_CHANNELS;
			nvic_priorites[index] = nvic_priority;
			uint8_t top_priority = nvic_priorites[0];
			for (uint8_t i=1; i < (sizeof(nvic_priorites)/sizeof(nvic_priorites[0])); i++) {
				if (top_priority > nvic_priorites[i]) top_priority = nvic_priorites[i];
			}
			NVIC_SET_PRIORITY(IRQ_PIT, top_priority);
		}
	}
	operator IRQ_NUMBER_t() {
		if (channel) {
			return IRQ_PIT;
		}
		return (IRQ_NUMBER_t)NVIC_NUM_INTERRUPTS;
	}
private:
	IMXRT_PIT_CHANNEL_t *channel = nullptr;
	uint8_t nvic_priority = 128;
	static uint8_t nvic_priorites[4];
	bool beginCycles(void (*funct)(), uint32_t cycles);
};

#endif
