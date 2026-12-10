/*

Copyright (c) 2017-2025, Feral Interactive and the GameMode contributors
Copyright (c) 2019, Intel Corporation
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

#define _GNU_SOURCE

#include "common-power.h"
#include "common-logging.h"

#include <linux/limits.h>
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <glob.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static bool read_file_in_dir(const char *dir, const char *file, char *dest, size_t n)
{
	char path[PATH_MAX];
	int ret = snprintf(path, sizeof(path), "%s/%s", dir, file);
	if (ret < 0 || ret >= (int)sizeof(path)) {
		LOG_ERROR("Path length overrun");
		return false;
	}

	FILE *f = fopen(path, "r");
	if (!f) {
		LOG_ERROR("Failed to open file for read %s\n", path);
		return false;
	}

	size_t read = fread(dest, 1, n, f);

	/* Close before we do any error checking */
	fclose(f);

	if (read <= 0) {
		LOG_ERROR("Failed to read contents of %s: (%s)\n", path, strerror(errno));
		return false;
	}

	if (read >= n) {
		LOG_ERROR("File contained more data than expected %s\n", path);
		return false;
	}

	/* Ensure we're null terminated */
	dest[read] = '\0';

	/* Trim whitespace off the end */
	while (read > 0 && isspace(dest[read - 1])) {
		dest[read - 1] = '\0';
		read--;
	}

	return true;
}

static bool get_energy_uj(const char *rapl_name, uint32_t *energy_uj)
{
	glob_t glo = { 0 };
	static const char *path = "/sys/class/powercap/intel-rapl/intel-rapl:0/intel-rapl:0:*";

	/* Assert some sanity on this glob */
	if (glob(path, GLOB_NOSORT, NULL, &glo) != 0) {
		LOG_ERROR("glob failed for RAPL paths: (%s)\n", strerror(errno));
		return false;
	}

	/* If the glob doesn't find anything, this most likely means we don't
	 * have an Intel CPU or we have a kernel which does not support RAPL on
	 * our CPU.
	 */
	if (glo.gl_pathc < 1) {
		LOG_ONCE(MSG,
		         "Intel RAPL interface not found in sysfs. "
		         "This is only problematic if you expected Intel iGPU "
		         "power threshold optimization.");
		globfree(&glo);
		return false;
	}

	/* Walk the glob set */
	for (size_t i = 0; i < glo.gl_pathc; i++) {
		char name[32];
		if (!read_file_in_dir(glo.gl_pathv[i], "name", name, sizeof(name))) {
			return false;
		}

		/* We're searching for the directory where the file named "name"
		 * contains the contents rapl_name. */
		if (strncmp(name, rapl_name, sizeof(name)) != 0) {
			continue;
		}

		char energy_uj_str[32];
		if (!read_file_in_dir(glo.gl_pathv[i], "energy_uj", energy_uj_str, sizeof(energy_uj_str))) {
			return false;
		}

		char *end = NULL;
		long long energy_uj_ll = strtoll(energy_uj_str, &end, 10);
		if (end == energy_uj_str) {
			LOG_ERROR("Invalid energy_uj contents: %s\n", energy_uj_str);
			return false;
		}

		if (energy_uj_ll < 0) {
			LOG_ERROR("Value of energy_uj is out of expected bounds: %lld\n", energy_uj_ll);
			return false;
		}

		/* Go ahead and clamp to 32 bits.  We assume 32 bits later when
		 * taking deltas and wrapping at 32 bits is exactly what the Linux
		 * kernel's turbostat utility does so it's probably right.
		 */
		*energy_uj = (uint32_t)energy_uj_ll;
		return true;
	}

	/* If we got here then the CPU and Kernel support RAPL and all our file
	 * access has succeeded but we failed to find an entry with the right
	 * name.  This most likely means we're asking for "uncore" but are on a
	 * machine that doesn't have an integrated GPU.
	 */
	return false;
}

bool get_cpu_energy_uj(uint32_t *energy_uj)
{
	return get_energy_uj("core", energy_uj);
}

bool get_igpu_energy_uj(uint32_t *energy_uj)
{
	return get_energy_uj("uncore", energy_uj);
}

static bool read_u64(const char *path, int base, uint64_t *out)
{
	FILE *f = fopen(path, "r");
	if (!f)
		return false;
	char buf[32];
	bool ok = fgets(buf, sizeof(buf), f) != NULL;
	fclose(f);
	if (!ok || !isxdigit((unsigned char)buf[0]))
		return false;
	char *end;
	errno = 0;
	unsigned long long v = strtoull(buf, &end, base);
	if (errno != 0 || end == buf)
		return false;
	*out = v;
	return true;
}

/* Integrated Intel graphics: PCI 0000:00:02.0, vendor 0x8086, driven by i915 or xe */
static bool is_intel_igpu(const char *card)
{
	char path[PATH_MAX], target[PATH_MAX];
	uint64_t vendor;

	snprintf(path, sizeof(path), "%s/device", card);
	if (!realpath(path, target) || strcmp(basename(target), "0000:00:02.0") != 0)
		return false;

	snprintf(path, sizeof(path), "%s/device/vendor", card);
	if (!read_u64(path, 16, &vendor) || vendor != 0x8086)
		return false;

	snprintf(path, sizeof(path), "%s/device/driver", card);
	if (!realpath(path, target))
		return false;
	const char *driver = basename(target);
	return strcmp(driver, "i915") == 0 || strcmp(driver, "xe") == 0;
}

static bool is_runtime_suspended(const char *card)
{
	char path[PATH_MAX], status[32] = { 0 };
	snprintf(path, sizeof(path), "%s/device/power/runtime_status", card);
	FILE *f = fopen(path, "r");
	if (!f)
		return false;
	bool ok = fgets(status, sizeof(status), f) != NULL;
	fclose(f);
	return ok && strncmp(status, "suspend", 7) == 0;
}

/* /sys/class/drm/cardN, not a connector such as cardN-eDP-1 */
static bool is_card_node(const char *card)
{
	const char *name = strrchr(card, '/');
	name = name ? name + 4 + 1 : card + 4;
	if (*name == '\0')
		return false;
	for (; *name; name++)
		if (!isdigit((unsigned char)*name))
			return false;
	return true;
}

/* PCI display controller (class 0x03xxxx) */
static bool is_pci_display(const char *card)
{
	char path[PATH_MAX];
	uint64_t class;
	snprintf(path, sizeof(path), "%s/device/class", card);
	return read_u64(path, 16, &class) && (class >> 16) == 0x03;
}

bool get_igpu_throttle_sample(struct igpu_throttle_sample *sample)
{
	/* i915 paths first, then xe */
	static const char *idle_files[] = {
		"gt/gt0/rc6_residency_ms",
		"device/tile0/gt0/gtidle/idle_residency_ms",
	};
	static const char *pl1_files[] = {
		"gt/gt0/throttle_reason_pl1",
		"device/tile0/gt0/freq0/throttle/reason_pl1",
	};
	glob_t glo = { 0 };
	bool ok = false;

	if (glob("/sys/class/drm/card[0-9]*", GLOB_NOSORT, NULL, &glo) != 0) {
		globfree(&glo);
		return false;
	}

	/* With another GPU in the system the game may not be rendering on the iGPU */
	const char *igpu = NULL;
	for (size_t i = 0; i < glo.gl_pathc; i++) {
		if (!is_card_node(glo.gl_pathv[i]))
			continue;
		if (is_intel_igpu(glo.gl_pathv[i])) {
			igpu = glo.gl_pathv[i];
		} else if (is_pci_display(glo.gl_pathv[i])) {
			LOG_ONCE(MSG, "Found a second GPU, not using iGPU throttle data\n");
			igpu = NULL;
			break;
		}
	}

	for (size_t i = 0; igpu && i < glo.gl_pathc && !ok; i++) {
		if (glo.gl_pathv[i] != igpu)
			continue;

		char path[PATH_MAX];
		char st_path[PATH_MAX];
		uint64_t suspended_time = 0, suspended_time_after = 0;
		snprintf(st_path,
		         sizeof(st_path),
		         "%s/device/power/runtime_suspended_time",
		         glo.gl_pathv[i]);
		read_u64(st_path, 10, &suspended_time);
		bool suspended = is_runtime_suspended(glo.gl_pathv[i]);

		for (size_t k = 0; k < sizeof(idle_files) / sizeof(idle_files[0]); k++) {
			char pl1_path[PATH_MAX];
			uint64_t idle = 0, pl1 = 0;
			snprintf(path, sizeof(path), "%s/%s", glo.gl_pathv[i], idle_files[k]);
			snprintf(pl1_path, sizeof(pl1_path), "%s/%s", glo.gl_pathv[i], pl1_files[k]);

			if (suspended) {
				/* Reading the counters would wake the GPU; only check they exist */
				if (access(path, R_OK) != 0 || access(pl1_path, R_OK) != 0)
					continue;
			} else if (!read_u64(path, 10, &idle) || !read_u64(pl1_path, 10, &pl1) || idle == 0) {
				/* A zero idle counter means GT idle states are not working */
				continue;
			}

			/* A suspend during the reads leaves the counters inconsistent with it */
			read_u64(st_path, 10, &suspended_time_after);
			if (suspended_time_after != suspended_time)
				suspended = true;

			struct timespec ts;
			clock_gettime(CLOCK_MONOTONIC, &ts);
			sample->time_ms = (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
			sample->suspended = suspended;
			sample->suspended_time_ms = suspended_time_after;
			sample->idle_ms = idle;
			sample->pl1_throttled = pl1 != 0;
			ok = true;
			break;
		}
	}
	globfree(&glo);
	return ok;
}
