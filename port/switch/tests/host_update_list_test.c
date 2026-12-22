/*
HOST_UPDATE_LIST_TEST.C

The self-updater's check of a release's list of its files
(port/switch/host/host_update_list.c), built and run anywhere:

	cc -Iport/switch/host -Ichupathingyce/port/third_party/monocypher \
	  port/switch/tests/host_update_list_test.c port/switch/host/host_update_list.c \
	  chupathingyce/port/third_party/monocypher/monocypher.c \
	  chupathingyce/port/third_party/monocypher/monocypher-ed25519.c -o host_update_list_test

The keys here are made in the test from fixed seeds, and sign nothing else.
*/

#include "host_update_list.h"

#include "monocypher-ed25519.h"

#include <stdio.h>
#include <string.h>

#define ASSET "halo-switch-release.zip"
#define SHA_RELEASE "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff"
#define SHA_DEBUG "ffeeddccbbaa99887766554433221100ffeeddccbbaa99887766554433221100"

static unsigned char secret[2][64];
static unsigned char keys[3][32];
static int failures;

static void expect(int condition, const char *what)
{
	if (!condition)
	{
		printf("FAILED: %s\n", what);
		failures++;
	}
}

/* the .sig of text by key which: 128 hex digits and a line feed */
static size_t sign(int which, const char *text, size_t length, char *signature_text)
{
	unsigned char signature[64];
	int index;

	crypto_ed25519_sign(signature, secret[which], (const unsigned char *)text, length);
	for (index = 0; index < 64; index++)
		snprintf(signature_text + index * 2, 3, "%02x", signature[index]);
	signature_text[128] = '\n';
	return 129;
}

/* whether text, signed by key which, is taken as build's list for ASSET */
static int taken(int which, const char *text, long build, unsigned long long *size, unsigned char *sha256, char *error)
{
	char signature_text[HOST_UPDATE_SIGNATURE_MAXIMUM];
	size_t signature_size = sign(which, text, strlen(text), signature_text);

	return host_update_list_check(text, strlen(text), signature_text, signature_size, keys, 3, build, ASSET, size,
		sha256, error, 256);
}

static int refused_as_signed(const char *text, long build)
{
	unsigned long long size = 0;
	unsigned char sha256[HOST_UPDATE_SHA256_SIZE];
	char error[256] = "";
	int result = taken(0, text, build, &size, sha256, error);

	return !result && error[0];
}

int main(void)
{
	static const char good[] =
		"{\n"
		"  \"format\": \"warthog-switch-updates 1\",\n"
		"  \"build\": 57,\n"
		"  \"version\": \"0.8.0d-beta1\",\n"
		"  \"commit\": \"0123456789abcdef0123456789abcdef01234567\",\n"
		"  \"later\": {\"a\": [1, 2, {\"b\": null}], \"c\": \"x\\\"y\"},\n"
		"  \"files\": [\n"
		"    {\"name\": \"halo-switch-debug.zip\", \"size\": 19223344, \"sha256\": \"" SHA_DEBUG "\"},\n"
		"    {\"name\": \"" ASSET "\", \"size\": 17811234, \"sha256\": \"" SHA_RELEASE "\", \"kind\": \"zip\"}\n"
		"  ]\n"
		"}\n";
	unsigned char seed[32];
	unsigned char sha256[HOST_UPDATE_SHA256_SIZE];
	unsigned char other_secret[64], other_public[32];
	unsigned long long size = 0;
	char signature_text[HOST_UPDATE_SIGNATURE_MAXIMUM], error[256] = "";
	char changed[sizeof(good)];
	size_t signature_size;

	/* keys[0] and keys[2] are the build's; keys[1] is all zeros, no key */
	memset(seed, 0x11, sizeof(seed));
	crypto_ed25519_key_pair(secret[0], keys[0], seed);
	memset(seed, 0x22, sizeof(seed));
	crypto_ed25519_key_pair(secret[1], keys[2], seed);
	memset(seed, 0x33, sizeof(seed));
	crypto_ed25519_key_pair(other_secret, other_public, seed);

	/* a signed list of the build asked for */
	expect(taken(0, good, 57, &size, sha256, error), "a signed list is taken");
	expect(size == 17811234ULL, "the archive's size is the list's");
	expect(sha256[0] == 0x00 && sha256[1] == 0x11 && sha256[15] == 0xff && sha256[31] == 0xff, "the SHA-256 is the list's");
	expect(taken(1, good, 57, &size, sha256, error), "a list signed by the second key is taken");

	/* the signature */
	signature_size = sign(0, good, strlen(good), signature_text);
	expect(host_update_list_check(good, strlen(good), signature_text, 128, keys, 3, 57, ASSET, &size, sha256, error,
		sizeof(error)), "a signature without a line feed is taken");
	expect(!host_update_list_check(good, strlen(good), signature_text, 0, keys, 3, 57, ASSET, &size, sha256, error,
		sizeof(error)) && error[0], "no signature is refused");
	expect(!host_update_list_check(good, strlen(good), signature_text, 100, keys, 3, 57, ASSET, &size, sha256, error,
		sizeof(error)), "a cut signature is refused");
	signature_text[5] = signature_text[5] == '0' ? '1' : '0';
	expect(!host_update_list_check(good, strlen(good), signature_text, signature_size, keys, 3, 57, ASSET, &size,
		sha256, error, sizeof(error)), "a changed signature is refused");
	signature_size = sign(0, good, strlen(good), signature_text);
	signature_text[7] = 'G';
	expect(!host_update_list_check(good, strlen(good), signature_text, signature_size, keys, 3, 57, ASSET, &size,
		sha256, error, sizeof(error)), "a signature that is not hex is refused");
	{
		unsigned char signature[64];
		int index;

		crypto_ed25519_sign(signature, other_secret, (const unsigned char *)good, strlen(good));
		for (index = 0; index < 64; index++)
			snprintf(signature_text + index * 2, 3, "%02x", signature[index]);
		expect(!host_update_list_check(good, strlen(good), signature_text, 128, keys, 3, 57, ASSET, &size, sha256,
			error, sizeof(error)), "a list signed by another key is refused");
		expect(strstr(error, "not signed with a release key") != NULL, "and says so");
	}
	/* a changed list under the good list's signature */
	signature_size = sign(0, good, strlen(good), signature_text);
	memcpy(changed, good, sizeof(good));
	*strstr(changed, "17811234") = '2';
	expect(!host_update_list_check(changed, strlen(changed), signature_text, signature_size, keys, 3, 57, ASSET, &size,
		sha256, error, sizeof(error)), "a changed list is refused");
	/* a build with no key installs nothing */
	{
		static const unsigned char none[2][32];

		expect(!host_update_list_check(good, strlen(good), signature_text, signature_size, none, 2, 57, ASSET, &size,
			sha256, error, sizeof(error)), "a build with no key takes no list");
		expect(strstr(error, "no release key") != NULL, "and says so");
		/* (nor one signed by the key of all zeros' own name) */
		expect(!host_update_list_check(good, strlen(good), signature_text, signature_size, keys + 1, 1, 57, ASSET,
			&size, sha256, error, sizeof(error)), "the empty key is no key");
	}

	/* signed, but not this build's list */
	expect(refused_as_signed(good, 58), "another build's list is refused");
	expect(refused_as_signed(good, 0), "no build is refused");
	expect(refused_as_signed("{\"format\": \"chupathingyce-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 5, \"sha256\": \"" SHA_RELEASE "\"}]}", 57), "the game's own list is refused");
	expect(refused_as_signed("{\"build\": 57, \"files\": [{\"name\": \"" ASSET "\", \"size\": 5, \"sha256\": \""
		SHA_RELEASE "\"}]}", 57), "a list with no format is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 5, \"sha256\": \"" SHA_RELEASE "\"}]}", 57), "a list with no build is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57}", 57),
		"a list with no files is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": []}", 57),
		"a list that does not name the archive is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": "
		"\"halo-switch-debug.zip\", \"size\": 5, \"sha256\": \"" SHA_DEBUG "\"}]}", 57),
		"a list with the other flavour alone is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 5, \"sha256\": \"" SHA_RELEASE "\"}, {\"name\": \"" ASSET "\", \"size\": 6, \"sha256\": \""
		SHA_DEBUG "\"}]}", 57), "a list that names the archive twice is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"build\": 58, \"files\": "
		"[{\"name\": \"" ASSET "\", \"size\": 5, \"sha256\": \"" SHA_RELEASE "\"}]}", 57),
		"a list with two builds is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"sha256\": \"" SHA_RELEASE "\"}]}", 57), "an archive with no size is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 0, \"sha256\": \"" SHA_RELEASE "\"}]}", 57), "an empty archive is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 99999999999, \"sha256\": \"" SHA_RELEASE "\"}]}", 57), "an archive too large is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 1.5e3, \"sha256\": \"" SHA_RELEASE "\"}]}", 57), "a size that is not a whole number is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 5}]}", 57), "an archive with no SHA-256 is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 5, \"sha256\": \"00112233445566778899AABBCCDDEEFF00112233445566778899aabbccddeeff\"}]}", 57),
		"a SHA-256 in capitals is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 5, \"sha256\": \"0011\"}]}", 57), "a short SHA-256 is refused");

	/* signed, but not JSON of that shape */
	expect(refused_as_signed("", 57), "an empty list is refused");
	expect(refused_as_signed("[]", 57), "a list that is no object is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 5, \"sha256\": \"" SHA_RELEASE "\"}]", 57), "a cut list is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 5, \"sha256\": \"" SHA_RELEASE "\"}]} x", 57), "a list with more after it is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 5, \"sha256\": \"" SHA_RELEASE "\"}], \"deep\": [[[[[[[[[[[[1]]]]]]]]]]]]}", 57),
		"a list nested too deep is refused");
	expect(refused_as_signed("{\"format\": \"warthog-switch-updates 1\", \"build\": 57, \"files\": [{\"name\": \"" ASSET
		"\", \"size\": 5, \"sha256\": \"" SHA_RELEASE, 57), "a list cut inside a string is refused");
	{
		static char large[HOST_UPDATE_LIST_MAXIMUM + 64];

		memset(large, ' ', sizeof(large) - 1);
		memcpy(large, good, strlen(good));
		expect(refused_as_signed(large, 57), "a list too large is refused");
	}

	if (failures)
	{
		printf("%d failed\n", failures);
		return 1;
	}
	printf("host_update_list_test: all passed\n");
	return 0;
}
