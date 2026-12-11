/*

Copyright (c) 2017-2025, Feral Interactive and the GameMode contributors
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

 * Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.
 * Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
 * Neither the name of Feral Interactive nor the names of its contributors
   may be used to endorse or promote products derived from this software
   without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.

 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

/**
 * Get the amount of energy used to date by the CPU in microjoules
 */
bool get_cpu_energy_uj(uint32_t *energy_uj);

/**
 * Get the amount of energy used to date by the integrated GPU in microjoules
 */
bool get_igpu_energy_uj(uint32_t *energy_uj);

/**
 * Snapshot of the integrated GPU's idle residency and package power limit throttle state,
 * read from the i915 or xe driver's world-readable sysfs files.
 */
struct igpu_throttle_sample {
	uint64_t idle_ms;           /* cumulative GT idle (RC6) residency */
	uint64_t time_ms;           /* CLOCK_MONOTONIC when sampled */
	bool pl1_throttled;         /* GT frequency currently limited by the package PL1 power limit */
	uint64_t suspended_time_ms; /* cumulative runtime-suspended time of the GPU */
	bool suspended;             /* GPU runtime-suspended; idle_ms and pl1_throttled are not valid */
};

/**
 * Read an iGPU throttle sample. Returns false if no Intel iGPU with these files exists.
 */
bool get_igpu_throttle_sample(struct igpu_throttle_sample *sample);
