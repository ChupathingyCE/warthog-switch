/*
HOST_UPDATE_LIST.H

A release's list of its update files, which the self-updater (host_update.c)
reads before it downloads anything: updates.json, an asset of the release
build-<number> like its archives, and updates.json.sig beside it.

	{
	  "format": "warthog-switch-updates 1",
	  "build": 57,
	  "version": "0.8.0d-beta1",
	  "commit": "<the commit the release was built from>",
	  "files": [
	    {"name": "halo-switch-release.zip", "size": 17811234,
	     "sha256": "<64 lowercase hex digits>"},
	    {"name": "halo-switch-debug.zip", "size": 19223344,
	     "sha256": "<64 lowercase hex digits>"}
	  ]
	}

updates.json.sig is the Ed25519 signature of the list's exact bytes, as 128
hex digits, by one of the release keys the program is built with (the game's
port/linux/src/update_key.h: the keys its own releases are signed with). The
list names the build it is for and each archive's size and SHA-256, so its
one signature covers them, and fits that build only. A list may have fields
and files this does not know; they are passed over.

An archive is installed only when the list's signature checks, the list is
the build's that was asked for, and the archive that arrived is the size and
has the SHA-256 the list gives. A release with no list, or with one that
does not check, is not installed.

Only bytes, sizes and strings cross here: nothing of the console's, so the
port's tests build it anywhere (port/switch/tests/host_update_list_test.c).
*/

#ifndef HOST_UPDATE_LIST_H
#define HOST_UPDATE_LIST_H

#include <stddef.h>

#define HOST_UPDATE_LIST_NAME "updates.json"
#define HOST_UPDATE_LIST_FORMAT "warthog-switch-updates 1"

enum
{
	HOST_UPDATE_LIST_MAXIMUM = 16 * 1024,
	/* 128 hex digits, and room for a line's end */
	HOST_UPDATE_SIGNATURE_MAXIMUM = 160,
	HOST_UPDATE_SHA256_SIZE = 32,
};

/* the largest archive a list may name */
#define HOST_UPDATE_ARCHIVE_MAXIMUM (512ULL * 1024 * 1024)

/* Whether list (list_size bytes) is signed by one of keys (key_count of
them; a key of all zeros is none) with signature_text (the .sig's contents),
is build's, and names asset: then the archive's size and SHA-256 into size
and sha256, and 1. If not, 0, and why in error, as a sentence for the
player. */
int host_update_list_check(const char *list, size_t list_size, const char *signature_text, size_t signature_size,
	const unsigned char (*keys)[32], int key_count, long build, const char *asset, unsigned long long *size,
	unsigned char sha256[HOST_UPDATE_SHA256_SIZE], char *error, size_t error_size);

#endif
