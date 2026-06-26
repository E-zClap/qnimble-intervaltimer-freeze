/*
PitTimer implementation. See PitTimer.h for the rationale.

This mirrors the Teensy core's IntervalTimer.cpp. The ONLY change from the core is in pit_timer_isr:
the channel flag (TFLG) is cleared whenever the channel has fired, regardless of whether a callback
is registered. The core cleared TFLG only when funct_table[i] was non-null, which let a fired-but-
unregistered channel keep its flag set and storm the shared PIT interrupt forever (board wedge).
*/

#include "PitTimer.h"

static void pit_timer_isr(void);

#define NUM_CHANNELS 4
static void (*funct_table[4])(void) __attribute((aligned(32))) = {nullptr, nullptr, nullptr, nullptr};
uint8_t PitTimer::nvic_priorites[4] = {255, 255, 255, 255};


bool PitTimer::beginCycles(void (*funct)(), uint32_t cycles)
{
	if (channel) {
		channel->TCTRL = 0;
		channel->TFLG = 1;
	} else {
		CCM_CCGR1 |= CCM_CCGR1_PIT(CCM_CCGR_ON);
		PIT_MCR = 1;
		channel = IMXRT_PIT_CHANNELS;
		while (1) {
			if (channel->TCTRL == 0) break;
			if (++channel >= IMXRT_PIT_CHANNELS + NUM_CHANNELS) {
				channel = NULL;
				return false;
			}
		}
	}
	int index = channel - IMXRT_PIT_CHANNELS;
	funct_table[index] = funct;
	channel->LDVAL = cycles;
	channel->TCTRL = 3;
	nvic_priorites[index] = nvic_priority;
	uint8_t top_priority = 255;
	for (int i=0; i < NUM_CHANNELS; i++) {
		if (top_priority > nvic_priorites[i]) top_priority = nvic_priorites[i];
	}
	attachInterruptVector(IRQ_PIT, &pit_timer_isr);
	NVIC_SET_PRIORITY(IRQ_PIT, top_priority);
	NVIC_ENABLE_IRQ(IRQ_PIT);
	return true;
}


void PitTimer::end() {
	if (channel) {
		int index = channel - IMXRT_PIT_CHANNELS;
		// TODO: disable IRQ_PIT, but only if all instances ended
		funct_table[index] = nullptr;
		channel->TCTRL = 0;
		channel->TFLG = 1;
		nvic_priorites[index] = 255;
		uint8_t top_priority = 255;
		for (int i=0; i < NUM_CHANNELS; i++) {
			if (top_priority > nvic_priorites[i]) top_priority = nvic_priorites[i];
		}
		NVIC_SET_PRIORITY(IRQ_PIT, top_priority);
		channel = 0;
	}
}


static void pit_timer_isr()
{
	IMXRT_PIT_CHANNEL_t *channel = IMXRT_PIT_CHANNELS;
	// FIX vs core IntervalTimer: clear TFLG whenever the channel fired, regardless of funct_table.
	// (Core form: `if (funct_table[i] != nullptr && channel->TFLG) {channel->TFLG = 1; ...}` left
	// the flag set when funct_table[i] was null -> infinite re-entry -> board wedge.)
	if (channel->TFLG) { channel->TFLG = 1; if (funct_table[0]) funct_table[0](); }
	channel++;
	if (channel->TFLG) { channel->TFLG = 1; if (funct_table[1]) funct_table[1](); }
	channel++;
	if (channel->TFLG) { channel->TFLG = 1; if (funct_table[2]) funct_table[2](); }
	channel++;
	if (channel->TFLG) { channel->TFLG = 1; if (funct_table[3]) funct_table[3](); }
}
