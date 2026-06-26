/*
  QNimble Quarto  -  IntervalTimer end()/begin() churn freezes the board
  =======================================================================
  Minimal reproduction of a board lock-up in the stock Teensy-core IntervalTimer, plus the fix
  (a project-local copy of the timer, PitTimer).

  Flip USE_FIX, re-flash, and compare:
      USE_FIX 0  ->  stock core IntervalTimer ->  the board FREEZES during the timer churn
      USE_FIX 1  ->  project-local PitTimer    ->  the board survives the whole run

  The loop does nothing but churn a live timer -- end() then begin(), over and over. With the stock
  core, a timer rollover during end() (callback already cleared, channel not yet disabled) leaves a
  PIT channel's flag set with no callback; the four channels share one interrupt vector, so the
  shared handler never clears it and the interrupt re-fires forever -- an interrupt storm that
  starves everything, USB included. The board wedges; only a re-flash / power-cycle recovers it.

  The fix (PitTimer.cpp) clears the flag whenever a channel has fired, regardless of the callback.

  Drive it from the host with reproduce.py.        Board FQBN: qnimble:imxrt:quarto
*/

#define USE_FIX 0      // 0 = buggy (stock IntervalTimer) ; 1 = fixed (PitTimer). Re-flash after changing.

#if USE_FIX
  #include "PitTimer.h"
  PitTimer       timer;
  static const char *MODE = "FIXED  (project PitTimer)";
#else
  IntervalTimer  timer;
  static const char *MODE = "BUGGY  (stock IntervalTimer)";
#endif

static const uint32_t TARGET = 500000;     // end/begin cycles to survive => the fix is proven
static const uint32_t REPORT = 50;         // heartbeat every REPORT cycles
static const unsigned PERIOD = 1;          // us; a lone timer must fire between end() and begin()

static void onTimer() { }                  // the timer only needs to be live; the body is irrelevant

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && (millis() - t0) < 3000) { }
  delay(200);
  Serial.print("READY mode="); Serial.println(MODE);
  Serial.println("send 'G' to start the timer churn");
}

void loop() {
  while (Serial.read() != 'G') { }

  for (uint32_t n = 1; n <= TARGET; n++) {
    timer.end();
    timer.begin(onTimer, PERIOD);         // churn a live timer: end then begin
    if ((n % REPORT) == 0) { Serial.print("churned "); Serial.println(n); }
  }

  timer.end();                            // stop the timer so the board stays responsive / flashable
  Serial.print("DONE "); Serial.println(TARGET);
  while (1) { }
}
