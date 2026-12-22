/*
HOST_UPDATE_LIST.C

The check of a release's list of its update files (host_update_list.h): its
signature, then the little of JSON it is written in.
*/

#include "host_update_list.h"

#include "monocypher-ed25519.h"

#include <stdio.h>
#include <string.h>

enum
{
	MAXIMUM_DEPTH = 8,
	MAXIMUM_NAME = 64,
};

struct list_json
{
	const char *at, *end;
};

struct list_file
{
	char name[MAXIMUM_NAME];
	unsigned long long size;
	unsigned char sha256[HOST_UPDATE_SHA256_SIZE];
	int has_name, has_size, has_sha256;
};

static int refused(char *error, size_t error_size, const char *why)
{
	if (error_size)
		snprintf(error, error_size, "%s", why);
	return 0;
}

static int hex_value(char digit)
{
	return digit >= '0' && digit <= '9' ? digit - '0' : digit >= 'a' && digit <= 'f' ? digit - 'a' + 10 : -1;
}

/* count bytes from exactly 2 * count lowercase hex digits */
static int hex_bytes(const char *text, size_t length, unsigned char *bytes, size_t count)
{
	size_t index;

	if (length != count * 2)
		return 0;
	for (index = 0; index < count; index++)
	{
		int high = hex_value(text[index * 2]), low = hex_value(text[index * 2 + 1]);

		if (high < 0 || low < 0)
			return 0;
		bytes[index] = (unsigned char)(high << 4 | low);
	}
	return 1;
}

/* ---------- the signature */

static int signature_checks(const char *list, size_t list_size, const char *signature_text, size_t signature_size,
	const unsigned char (*keys)[32], int key_count, int *any_key)
{
	static const unsigned char no_key[32];
	unsigned char signature[64];
	int index;

	*any_key = 0;
	for (index = 0; index < key_count; index++)
	{
		if (memcmp(keys[index], no_key, sizeof(no_key)))
			*any_key = 1;
	}
	/* (the digits, and nothing after them but the line's end) */
	while (signature_size && (signature_text[signature_size - 1] == '\n' || signature_text[signature_size - 1] == '\r' ||
		signature_text[signature_size - 1] == ' '))
		signature_size--;
	if (!hex_bytes(signature_text, signature_size, signature, sizeof(signature)))
		return 0;
	for (index = 0; index < key_count; index++)
	{
		if (memcmp(keys[index], no_key, sizeof(no_key)) &&
			crypto_ed25519_check(signature, keys[index], (const unsigned char *)list, list_size) == 0)
			return 1;
	}
	return 0;
}

/* ---------- the list's JSON */

static void json_space(struct list_json *json)
{
	while (json->at < json->end && (*json->at == ' ' || *json->at == '\t' || *json->at == '\n' || *json->at == '\r'))
		json->at++;
}

static int json_take(struct list_json *json, char c)
{
	json_space(json);
	if (json->at < json->end && *json->at == c)
	{
		json->at++;
		return 1;
	}
	return 0;
}

/* a string: where its characters are and how many, as written (*plain: none
of them escaped) */
static int json_string(struct list_json *json, const char **text, size_t *length, int *plain)
{
	if (!json_take(json, '"'))
		return 0;
	*text = json->at;
	*plain = 1;
	while (json->at < json->end && *json->at != '"')
	{
		if ((unsigned char)*json->at < 0x20)
			return 0;
		if (*json->at == '\\')
		{
			*plain = 0;
			json->at++;
			if (json->at >= json->end)
				return 0;
		}
		json->at++;
	}
	if (json->at >= json->end)
		return 0;
	*length = (size_t)(json->at - *text);
	json->at++;
	return 1;
}

/* a whole number of at most 18 digits */
static int json_number(struct list_json *json, unsigned long long *value)
{
	int digits = 0;

	json_space(json);
	*value = 0;
	while (json->at < json->end && *json->at >= '0' && *json->at <= '9')
	{
		if (++digits > 18)
			return 0;
		*value = *value * 10 + (unsigned long long)(*json->at - '0');
		json->at++;
	}
	/* (no fraction, exponent or sign: a size or a build number has none) */
	if (json->at < json->end && (*json->at == '.' || *json->at == 'e' || *json->at == 'E'))
		return 0;
	return digits > 0;
}

/* passes over any value */
static int json_skip(struct list_json *json, int depth)
{
	const char *text;
	size_t length;
	int plain;

	json_space(json);
	if (json->at >= json->end || depth > MAXIMUM_DEPTH)
		return 0;
	if (*json->at == '"')
		return json_string(json, &text, &length, &plain);
	if (*json->at == '{' || *json->at == '[')
	{
		char close = *json->at == '{' ? '}' : ']';
		int object = *json->at == '{';

		json->at++;
		if (json_take(json, close))
			return 1;
		do
		{
			if (object && (!json_string(json, &text, &length, &plain) || !json_take(json, ':')))
				return 0;
			if (!json_skip(json, depth + 1))
				return 0;
		} while (json_take(json, ','));
		return json_take(json, close);
	}
	/* a number or a literal: its characters */
	text = json->at;
	while (json->at < json->end && ((*json->at >= '0' && *json->at <= '9') || (*json->at >= 'a' && *json->at <= 'z') ||
		(*json->at >= 'A' && *json->at <= 'Z') || *json->at == '-' || *json->at == '+' || *json->at == '.'))
		json->at++;
	return json->at > text;
}

static int key_is(const char *text, size_t length, const char *name)
{
	return length == strlen(name) && !memcmp(text, name, length);
}

/* one of "files": {"name": ..., "size": ..., "sha256": ...} */
static int json_file(struct list_json *json, struct list_file *file)
{
	const char *key, *text;
	size_t key_length, length;
	int plain;

	memset(file, 0, sizeof(*file));
	if (!json_take(json, '{'))
		return 0;
	if (json_take(json, '}'))
		return 1;
	do
	{
		if (!json_string(json, &key, &key_length, &plain) || !json_take(json, ':'))
			return 0;
		if (key_is(key, key_length, "name"))
		{
			if (file->has_name || !json_string(json, &text, &length, &plain) || !plain || !length ||
				length >= sizeof(file->name))
				return 0;
			memcpy(file->name, text, length);
			file->has_name = 1;
		}
		else if (key_is(key, key_length, "size"))
		{
			if (file->has_size || !json_number(json, &file->size))
				return 0;
			file->has_size = 1;
		}
		else if (key_is(key, key_length, "sha256"))
		{
			if (file->has_sha256 || !json_string(json, &text, &length, &plain) ||
				!hex_bytes(text, length, file->sha256, sizeof(file->sha256)))
				return 0;
			file->has_sha256 = 1;
		}
		else if (!json_skip(json, 2))
			return 0;
	} while (json_take(json, ','));
	return json_take(json, '}');
}

int host_update_list_check(const char *list, size_t list_size, const char *signature_text, size_t signature_size,
	const unsigned char (*keys)[32], int key_count, long build, const char *asset, unsigned long long *size,
	unsigned char sha256[HOST_UPDATE_SHA256_SIZE], char *error, size_t error_size)
{
	struct list_json json;
	struct list_file file, found;
	const char *key, *text;
	size_t key_length, length;
	unsigned long long list_build = 0;
	int plain, any_key, has_format = 0, has_build = 0, has_files = 0, matches = 0;

	if (!list || !list_size || list_size > HOST_UPDATE_LIST_MAXIMUM || !signature_text)
		return refused(error, error_size, "The release's list of its files is not one this build can read.");
	/* the signature first: nothing of a list is read before it checks */
	if (!signature_checks(list, list_size, signature_text, signature_size, keys, key_count, &any_key))
		return refused(error, error_size, any_key ?
			"The release's list of its files is not signed with a release key, so the update is not installed." :
			"This build has no release key to check an update with, so it installs none.");
	json.at = list;
	json.end = list + list_size;
	memset(&found, 0, sizeof(found));
	if (!json_take(&json, '{'))
		goto unreadable;
	do
	{
		if (!json_string(&json, &key, &key_length, &plain) || !json_take(&json, ':'))
			goto unreadable;
		if (key_is(key, key_length, "format"))
		{
			if (has_format || !json_string(&json, &text, &length, &plain) || !plain ||
				!key_is(text, length, HOST_UPDATE_LIST_FORMAT))
				goto unreadable;
			has_format = 1;
		}
		else if (key_is(key, key_length, "build"))
		{
			if (has_build || !json_number(&json, &list_build))
				goto unreadable;
			has_build = 1;
		}
		else if (key_is(key, key_length, "files"))
		{
			if (has_files || !json_take(&json, '['))
				goto unreadable;
			has_files = 1;
			if (!json_take(&json, ']'))
			{
				do
				{
					if (!json_file(&json, &file))
						goto unreadable;
					if (file.has_name && !strcmp(file.name, asset))
					{
						found = file;
						matches++;
					}
				} while (json_take(&json, ','));
				if (!json_take(&json, ']'))
					goto unreadable;
			}
		}
		else if (!json_skip(&json, 1))
			goto unreadable;
	} while (json_take(&json, ','));
	if (!json_take(&json, '}'))
		goto unreadable;
	json_space(&json);
	if (json.at != json.end || !has_format || !has_build || !has_files)
		goto unreadable;
	if (build <= 0 || list_build != (unsigned long long)build)
		return refused(error, error_size, "The release's list of its files is another build's, so the update is not installed.");
	if (matches != 1 || !found.has_size || !found.has_sha256 || !found.size || found.size > HOST_UPDATE_ARCHIVE_MAXIMUM)
		return refused(error, error_size, "The release's list of its files does not name this build's archive, so the update is not installed.");
	*size = found.size;
	memcpy(sha256, found.sha256, HOST_UPDATE_SHA256_SIZE);
	return 1;

unreadable:
	return refused(error, error_size, "The release's list of its files is not one this build can read.");
}
