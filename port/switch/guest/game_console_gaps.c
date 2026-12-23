/*
GAME_CONSOLE_GAPS.C

Game functions the Switch's build calls but the game builds to nothing on a
console. The game takes it that no console has the game list
(HALO_GAME_BROWSER: halo_console_features.h, "which no console build has"),
and the Switch does: so units built for the game list (profile_names.c,
lobby_screen.c, server_commands.c, network_server_manager.c, probe.c) call
what a console leaves out (Delta's device identity, the Guide's party and
friends, Steam, MCC maps). Each answers here as the game would with that
part away. They go when upstream gates its callers as it gates these.
*/

#include <stdio.h>
#include <string.h>

/* ---------- Delta's device identity (port/linux/src/identity.c, out under
HALO_CONSOLE_NO_DELTA_IDENTITY) */

#define IDENTITY_ID_SIZE 16

/* (no verified players: no name passes for one's handle) */
int identity_impersonates(const char *name, const char *handle, int cut)
{
	(void)name;
	(void)handle;
	(void)cut;
	return 0;
}

/* (no verified mark to tell names apart by: the name as it is, which the
caller then shows as it is) */
int identity_unverified_name(const unsigned short *name, int length, unsigned short *out, int size)
{
	int index;

	for (index = 0; index < length && index < size && name[index]; index++)
		out[index] = name[index];
	return index;
}

static int hex_digit(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 :
		-1;
}

/* a profile's account file's line, read as the game reads it: 0 a guest
("guest"), 2 that account (32 hex digits, into account), 1 the copy's own
account for the owner, a guest for any other */
int identity_account_choice(const char *line, int owner, unsigned char *account)
{
	char text[80];
	const char *at = line ? line : "";
	int length, index;

	if ((unsigned char)at[0] == 0xEF && (unsigned char)at[1] == 0xBB && (unsigned char)at[2] == 0xBF)
		at += 3;
	while (*at == ' ' || *at == '\t')
		at++;
	snprintf(text, sizeof(text), "%s", at);
	length = (int)strlen(text);
	while (length && (text[length - 1] == ' ' || text[length - 1] == '\t' || text[length - 1] == '\r' ||
		text[length - 1] == '\n'))
	{
		length--;
	}
	text[length] = 0;
	if (!strcmp(text, "guest"))
		return 0;
	if (length == 2 * IDENTITY_ID_SIZE)
	{
		for (index = 0; index < IDENTITY_ID_SIZE; index++)
		{
			int high = hex_digit(text[2 * index]), low = hex_digit(text[2 * index + 1]);

			if (high < 0 || low < 0)
				break;
			account[index] = (unsigned char)(high << 4 | low);
		}
		if (index == IDENTITY_ID_SIZE)
			return 2;
	}
	return owner ? 1 : 0;
}

/* ---------- the Guide's party and friends (port/linux/src/browser.c, out
under HALO_CONSOLE_NO_GUIDE) */

struct social_party;
struct social_state;

/* (never a party: the serial never moves, so the caller's stays as it was) */
void browser_party_get(struct social_party *party, int *serial)
{
	(void)party;
	(void)serial;
}

int browser_social_get(struct social_state *state, int *serial)
{
	(void)state;
	(void)serial;
	return 0; /* BROWSER_SOCIAL_NONE */
}

/* ---------- Steam (port/linux/src/steam_bridge_pipe.c, out with HALO_MCC 0) */

int steam_link_progress(const char *id_text, unsigned long long *done, unsigned long long *total, char *error,
	int error_size)
{
	(void)id_text;
	if (done)
		*done = 0;
	if (total)
		*total = 0;
	if (error && error_size > 0)
		snprintf(error, (size_t)error_size, "%s", "no Steam on this console");
	return 5; /* STEAM_BRIDGE_ITEM_FAILED */
}

/* ---------- MCC maps (port/linux/game/mcc_workshop.c, out with HALO_MCC 0) */

struct mcc_workshop_item;

/* (no MCC maps, so no map has a Workshop item or a title of one) */
int mcc_workshop_listing(char const name[128], struct mcc_workshop_item *item)
{
	(void)name;
	(void)item;
	return 0;
}

int mcc_workshop_map_title(char const *level, const void *catalog_name, char const *item_title, char *title,
	unsigned size)
{
	(void)level;
	(void)catalog_name;
	(void)item_title;
	(void)title;
	(void)size;
	return 0;
}

/* ---------- Delta networks' issuer checks (identity.c, out under
HALO_CONSOLE_NO_DELTA_IDENTITY, which networks.c calls) */

struct identity_issuer;

/* (no key is one to trust, and no issuer certificate is well-formed or
signed: identity.h's IDENTITY_MALFORMED) */
int identity_key_weak(const unsigned char *public_key)
{
	(void)public_key;
	return 1;
}

int identity_parse_issuer(const unsigned char *data, int size, struct identity_issuer *issuer)
{
	(void)data;
	(void)size;
	(void)issuer;
	return 0;
}

int identity_check_issuer(const unsigned char *data, int size, const unsigned char (*roots)[32], int root_count,
	unsigned long now, struct identity_issuer *issuer)
{
	(void)data;
	(void)size;
	(void)roots;
	(void)root_count;
	(void)now;
	(void)issuer;
	return 1; /* IDENTITY_MALFORMED */
}

int identity_issuer_signed_by(const unsigned char *data, int size, const unsigned char *root)
{
	(void)data;
	(void)size;
	(void)root;
	return 0;
}

/* ---------- modern lighting's renderer questions and ray tracing (the
OpenGL and bgfx renderers' d3d8_gl.c and the host's
posix_modern_lighting_rt.c, neither in this build: deko3d draws, and no
trace is ready) */

struct ml_rt_part_use;

int halo_ml_renderer_bgfx(void)
{
	return 0;
}

int ml_rt_ready(void)
{
	return 0;
}

void ml_rt_world(unsigned int world)
{
	(void)world;
}

int ml_rt_level_begin(const void *key)
{
	(void)key;
	return 0;
}

void ml_rt_level_material(const void *vertices, int vertex_count, int vertex_stride, const unsigned short *triangles,
	int triangle_count, int texture, const float scale[2])
{
	(void)vertices;
	(void)vertex_count;
	(void)vertex_stride;
	(void)triangles;
	(void)triangle_count;
	(void)texture;
	(void)scale;
}

int ml_rt_level_end(void)
{
	return 0;
}

int ml_rt_part(const void *key, const void *vertices, int vertex_count, int kind, const unsigned short *indices,
	int index_count, int strip)
{
	(void)key;
	(void)vertices;
	(void)vertex_count;
	(void)kind;
	(void)indices;
	(void)index_count;
	(void)strip;
	return -2;
}

void ml_rt_object(int slot, int key, const struct ml_rt_part_use *parts, int part_count, const float *matrices,
	int node_count, unsigned int custom, unsigned int mask)
{
	(void)slot;
	(void)key;
	(void)parts;
	(void)part_count;
	(void)matrices;
	(void)node_count;
	(void)custom;
	(void)mask;
}

int ml_rt_static_mesh(const void *key, const float *positions, int vertex_count, const unsigned int *indices,
	int triangle_count)
{
	(void)key;
	(void)positions;
	(void)vertex_count;
	(void)indices;
	(void)triangle_count;
	return 0;
}

int ml_rt_mesh_find(const void *key)
{
	(void)key;
	return -1;
}

int ml_rt_mesh_add(const void *key, const float *positions, int vertex_count, const unsigned int *indices,
	int triangle_count)
{
	(void)key;
	(void)positions;
	(void)vertex_count;
	(void)indices;
	(void)triangle_count;
	return -1;
}

void ml_rt_instances_begin(void)
{
}

void ml_rt_instance(int mesh, const float transform[12], unsigned int custom, unsigned int mask)
{
	(void)mesh;
	(void)transform;
	(void)custom;
	(void)mask;
}

/* (alpha-tested textures for the trace: none made) */
int ml_rt_texture_find(const void *key)
{
	(void)key;
	return -2;
}

int ml_rt_texture_add(const void *key, const unsigned char *rgba, int width, int height)
{
	(void)key;
	(void)rgba;
	(void)width;
	(void)height;
	return -2;
}

/* ---------- Forge (HALO_CONSOLE_NO_FORGE: forge_ai_tags.c and
game_engine.c's vehicle homes are out, while forge.c is built and, without
--gc-sections here, linked with its calls of them; Forge never runs) */

struct forge_ai_catalog_entry;

long forge_ai_tags_catalog(char const *map, struct forge_ai_catalog_entry const **entries)
{
	(void)map;
	if (entries)
		*entries = 0;
	return 0;
}

unsigned char forge_ai_tags_faction(short faction, char const **name, char const **map)
{
	(void)faction;
	(void)name;
	(void)map;
	return 0;
}

short forge_ai_tags_faction_category(short faction)
{
	(void)faction;
	return -1;
}

short forge_ai_tags_faction_count(void)
{
	return 0;
}

short forge_ai_tags_faction_of(long tag_index)
{
	(void)tag_index;
	return -1;
}

long forge_ai_tags_import(char const *map, unsigned long group_tag, char const *path, char *why, int why_size)
{
	(void)map;
	(void)group_tag;
	(void)path;
	if (why && why_size > 0)
		snprintf(why, (size_t)why_size, "%s", "no Forge on this console");
	return -1;
}

unsigned char forge_ai_tags_imported(long tag_index)
{
	(void)tag_index;
	return 0;
}

unsigned char forge_ai_tags_map_readable(char const *map)
{
	(void)map;
	return 0;
}

unsigned char forge_ai_tags_offered(long tag_index)
{
	(void)tag_index;
	return 0;
}

unsigned char forge_ai_tags_pending(void)
{
	return 0;
}

char const *forge_ai_tags_source_map(long tag_index)
{
	(void)tag_index;
	return 0;
}

unsigned char forge_ai_tags_update(void)
{
	return 0;
}

void game_engine_vehicle_home_forget(long object_index)
{
	(void)object_index;
}

/* ---------- the game files service's fetch (port/linux/src/delta_services/
adapters/game_files_io.c, which this build leaves out with the rest of
delta_services: browser.c's list thread asks it each round) */

void delta_adapter_game_files_poll(void)
{
}
