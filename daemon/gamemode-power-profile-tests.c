/*

Copyright (c) 2026, the GameMode contributors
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

#include "gamemode.h"

#ifdef USE_ELOGIND
#include <elogind/sd-bus.h>
#else
#include <systemd/sd-bus.h>
#endif

#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* Exercise the real hold implementation without touching the host's system bus. */
enum TestScenario { MODERN, LEGACY, ABSENT, DENIED, EMPTY_REPLY, BAD_REPLY, BUS_DOWN };
static enum TestScenario scenario;
static int holds, releases, closes, unrefs;
static const char *held_destination;
static char bus_token, reply_token;

bool get_use_syslog(void)
{
	return false;
}

int __wrap_sd_bus_open_system(sd_bus **bus)
{
	if (scenario == BUS_DOWN)
		return -ECONNREFUSED;
	*bus = (sd_bus *)&bus_token;
	return 0;
}

void __wrap_sd_bus_close(sd_bus *bus)
{
	assert(bus == (sd_bus *)&bus_token);
	closes++;
}

sd_bus *__wrap_sd_bus_unref(sd_bus *bus)
{
	assert(bus == (sd_bus *)&bus_token);
	unrefs++;
	return NULL;
}

sd_bus_message *__wrap_sd_bus_message_unref(sd_bus_message *message)
{
	assert(!message || message == (sd_bus_message *)&reply_token);
	return NULL;
}

int __wrap_sd_bus_call_method(sd_bus *bus, const char *destination, const char *path,
                              const char *interface, const char *member, sd_bus_error *error,
                              sd_bus_message **reply, const char *types, ...)
{
	assert(bus == (sd_bus *)&bus_token);
	assert(strcmp(destination, interface) == 0);
	assert(strcmp(path,
	              destination[0] == 'o' ? "/org/freedesktop/UPower/PowerProfiles"
	                                    : "/net/hadess/PowerProfiles") == 0);
	va_list args;
	va_start(args, types);
	if (strcmp(member, "HoldProfile") == 0) {
		holds++;
		assert(strcmp(types, "sss") == 0);
		assert(strcmp(va_arg(args, const char *), "performance") == 0);
		assert(strcmp(va_arg(args, const char *), "GameMode is active") == 0);
		assert(strcmp(va_arg(args, const char *), "com.feralinteractive.GameMode") == 0);
		va_end(args);
		if (scenario == ABSENT || (scenario == LEGACY && holds == 1)) {
			sd_bus_error_set_const(error, SD_BUS_ERROR_SERVICE_UNKNOWN, "No profile service");
			return -ENOENT;
		}
		if (scenario == DENIED) {
			sd_bus_error_set_const(error, SD_BUS_ERROR_ACCESS_DENIED, "Not authorized");
			return -EACCES;
		}
		held_destination = destination;
	} else {
		releases++;
		assert(strcmp(member, "ReleaseProfile") == 0);
		assert(strcmp(types, "u") == 0);
		assert(va_arg(args, uint32_t) == 42);
		assert(strcmp(destination, held_destination) == 0);
		va_end(args);
	}
	*reply = (sd_bus_message *)&reply_token;
	return 1;
}

int __wrap_sd_bus_message_read(sd_bus_message *message, const char *types, ...)
{
	assert(message == (sd_bus_message *)&reply_token);
	assert(strcmp(types, "u") == 0);
	if (scenario == EMPTY_REPLY)
		return 0;
	if (scenario == BAD_REPLY)
		return -EBADMSG;
	va_list args;
	va_start(args, types);
	*va_arg(args, uint32_t *) = 42;
	va_end(args);
	return 1;
}

static void check(enum TestScenario test, enum GameModePowerProfileHoldResult expected,
                  int expected_holds)
{
	scenario = test;
	holds = releases = closes = unrefs = 0;
	held_destination = NULL;
	GameModePowerProfileHold *hold = NULL;
	assert(game_mode_create_power_profile_hold("performance", &hold) == expected);
	assert(holds == expected_holds);
	if (expected == GAME_MODE_POWER_PROFILE_HELD) {
		assert(hold);
		assert(closes == 0 && unrefs == 0);
		game_mode_destroy_power_profile_hold(hold);
		assert(releases == 1);
	} else {
		assert(!hold);
		assert(releases == 0);
	}
	assert(closes == (test == BUS_DOWN ? 0 : 1));
	assert(unrefs == closes);
}

int main(void)
{
	check(MODERN, GAME_MODE_POWER_PROFILE_HELD, 1);
	check(LEGACY, GAME_MODE_POWER_PROFILE_HELD, 2);
	check(ABSENT, GAME_MODE_POWER_PROFILE_UNAVAILABLE, 2);
	check(DENIED, GAME_MODE_POWER_PROFILE_FAILED, 1);
	check(EMPTY_REPLY, GAME_MODE_POWER_PROFILE_FAILED, 1);
	check(BAD_REPLY, GAME_MODE_POWER_PROFILE_FAILED, 1);
	check(BUS_DOWN, GAME_MODE_POWER_PROFILE_FAILED, 0);
	game_mode_destroy_power_profile_hold(NULL);
	puts("Power profile hold lifecycle and error cases passed");
	return 0;
}
