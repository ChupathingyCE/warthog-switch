/*
UPDATE_DRIVER.C

Runs the self-updater (port/switch/host/host_update.c) on the machine the
test runs on, for tools/test_switch_update.py: the card is a folder, GitHub
is another folder (the files of the release build-57), and the player
presses A to take the update and to leave each screen after it.

	update_driver <the card's folder> <the release's folder>
*/

#include "host.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>

#include "host_ui.h"

static const char *card, *release;
static int presses;

void host_logf(int priority, const char *format, ...)
{
	va_list arguments;

	va_start(arguments, format);
	printf("log %d: ", priority);
	vprintf(format, arguments);
	printf("\n");
	va_end(arguments);
}

void host_exit(int code)
{
	exit(code);
}

int host_https_clock_offset(long long *seconds)
{
	*seconds = 0;
	return 1;
}

const char *host_executable_root(void)
{
	return card;
}

const char *host_save_root(void)
{
	return card;
}

void padUpdate(PadState *pad)
{
	(void)pad;
}

/* A to take the update; then A and B, whichever a screen waits for */
u64 padGetButtonsDown(PadState *pad)
{
	(void)pad;
	return presses++ ? HidNpadButton_A | HidNpadButton_B : HidNpadButton_A;
}

const char *envGetArgv(void)
{
	return NULL;
}

int appletMainLoop(void)
{
	return 1;
}

void svcSleepThread(long long nanoseconds)
{
	(void)nanoseconds;
}

int host_ui_open(void)
{
	return 1;
}

void host_ui_close(void)
{
}

void host_ui_message(const char *title, const char *message, const char *const *keys)
{
	(void)keys;
	printf("screen: [%s] %s\n", title, message);
}

void host_ui_progress(const char *title, const char *message, long long done, long long total, const char *const *keys)
{
	(void)title;
	(void)message;
	(void)done;
	(void)total;
	(void)keys;
}

/* the latest release is build-57, and its files are the release folder's */
int host_https_get(const char *url, int follow_redirects, host_https_body body, void *context, char *location,
	size_t location_size, char *error, size_t error_size)
{
	static unsigned char buffer[7001];
	const char *name = strrchr(url, '/') + 1;
	char path[1024];
	FILE *file;
	size_t got;
	long total;

	(void)follow_redirects;
	if (!strcmp(name, "latest"))
	{
		snprintf(location, location_size, "https://github.com/ChupathingyCE/warthog-switch/releases/tag/build-57");
		return 302;
	}
	if (!strstr(url, "/releases/download/build-57/"))
		return 404;
	printf("get: %s\n", name);
	snprintf(path, sizeof(path), "%s/%s", release, name);
	file = fopen(path, "rb");
	if (!file)
		return 404;
	fseek(file, 0, SEEK_END);
	total = ftell(file);
	fseek(file, 0, SEEK_SET);
	while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0)
	{
		if (!body(context, buffer, got, total))
		{
			fclose(file);
			snprintf(error, error_size, "The download was stopped.");
			return -1;
		}
	}
	fclose(file);
	return 200;
}

int main(int argc, char **argv)
{
	PadState pad;

	if (argc != 3)
		return 2;
	card = argv[1];
	release = argv[2];
	host_update_offer(&pad);
	/* (the next start) */
	host_update_finish();
	return 0;
}
