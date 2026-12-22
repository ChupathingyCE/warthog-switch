/*
SWITCH.H (the update test's)

The little of libnx that host_update.c uses, for tools/test_switch_update.py:
the pad, the loader's argument, and the hashes. SHA-256 is a plain one (the
console's is the processor's); SHA-1, which only the shader keys' refresh
uses, is not run by the test and hashes nothing here.
*/

#ifndef UPDATE_TEST_SWITCH_H
#define UPDATE_TEST_SWITCH_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint64_t u64;
typedef uint32_t u32;

typedef struct
{
	int unused;
} PadState;

enum
{
	HidNpadButton_A = 1,
	HidNpadButton_B = 2,
};

void padUpdate(PadState *pad);
u64 padGetButtonsDown(PadState *pad);
const char *envGetArgv(void);
int appletMainLoop(void);
void svcSleepThread(long long nanoseconds);

#define SHA1_HASH_SIZE 20

typedef struct
{
	int unused;
} Sha1Context;

static inline void sha1ContextCreate(Sha1Context *context)
{
	(void)context;
}

static inline void sha1ContextUpdate(Sha1Context *context, const void *data, size_t size)
{
	(void)context;
	(void)data;
	(void)size;
}

static inline void sha1ContextGetHash(Sha1Context *context, void *hash)
{
	(void)context;
	memset(hash, 0, SHA1_HASH_SIZE);
}

#define SHA256_HASH_SIZE 32

typedef struct
{
	uint32_t state[8];
	unsigned char block[64];
	size_t have;
	uint64_t length;
} Sha256Context;

static inline uint32_t sha256_rotate(uint32_t value, int by)
{
	return value >> by | value << (32 - by);
}

static inline void sha256_block(Sha256Context *context, const unsigned char *block)
{
	static const uint32_t k[64] =
	{
		0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
		0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
		0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
		0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
		0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
		0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
		0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
		0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
	};
	uint32_t w[64], s[8];
	int index;

	for (index = 0; index < 16; index++)
		w[index] = (uint32_t)block[index * 4] << 24 | (uint32_t)block[index * 4 + 1] << 16 |
			(uint32_t)block[index * 4 + 2] << 8 | block[index * 4 + 3];
	for (index = 16; index < 64; index++)
		w[index] = w[index - 16] + w[index - 7] +
			(sha256_rotate(w[index - 15], 7) ^ sha256_rotate(w[index - 15], 18) ^ w[index - 15] >> 3) +
			(sha256_rotate(w[index - 2], 17) ^ sha256_rotate(w[index - 2], 19) ^ w[index - 2] >> 10);
	memcpy(s, context->state, sizeof(s));
	for (index = 0; index < 64; index++)
	{
		uint32_t first = s[7] + (sha256_rotate(s[4], 6) ^ sha256_rotate(s[4], 11) ^ sha256_rotate(s[4], 25)) +
			((s[4] & s[5]) ^ (~s[4] & s[6])) + k[index] + w[index];
		uint32_t second = (sha256_rotate(s[0], 2) ^ sha256_rotate(s[0], 13) ^ sha256_rotate(s[0], 22)) +
			((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));

		memmove(s + 1, s, 7 * sizeof(s[0]));
		s[4] += first;
		s[0] = first + second;
	}
	for (index = 0; index < 8; index++)
		context->state[index] += s[index];
}

static inline void sha256ContextCreate(Sha256Context *context)
{
	static const uint32_t start[8] =
	{
		0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
	};

	memcpy(context->state, start, sizeof(start));
	context->have = 0;
	context->length = 0;
}

static inline void sha256ContextUpdate(Sha256Context *context, const void *data, size_t size)
{
	const unsigned char *bytes = data;

	context->length += size;
	while (size)
	{
		size_t take = sizeof(context->block) - context->have < size ? sizeof(context->block) - context->have : size;

		memcpy(context->block + context->have, bytes, take);
		context->have += take;
		bytes += take;
		size -= take;
		if (context->have == sizeof(context->block))
		{
			sha256_block(context, context->block);
			context->have = 0;
		}
	}
}

static inline void sha256ContextGetHash(Sha256Context *context, void *hash)
{
	static const unsigned char padding[64] = { 0x80 };
	unsigned char length[8], *out = hash;
	uint64_t bits = context->length * 8;
	int index;

	for (index = 0; index < 8; index++)
		length[index] = (unsigned char)(bits >> (56 - 8 * index));
	sha256ContextUpdate(context, padding, (context->have < 56 ? 56 : 120) - context->have);
	sha256ContextUpdate(context, length, sizeof(length));
	for (index = 0; index < 8; index++)
	{
		out[index * 4] = (unsigned char)(context->state[index] >> 24);
		out[index * 4 + 1] = (unsigned char)(context->state[index] >> 16);
		out[index * 4 + 2] = (unsigned char)(context->state[index] >> 8);
		out[index * 4 + 3] = (unsigned char)context->state[index];
	}
}

#endif
