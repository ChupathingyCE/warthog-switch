/*
GAME_STATE.H

header included in hcex build.
*/

#ifndef __GAME_STATE_H
#define __GAME_STATE_H
#pragma once

/* ---------- constants */

/* ---------- macros */

/* ---------- structures */

struct game_state_header
{
	unsigned long allocation_size_checksum; // 0x0
	char map_name[256]; // 0x4
	char build_number[32]; // 0x104 TAG_STRING_LENGTH+1
	short player_count; // 0x124
	short difficulty; // 0x126
	unsigned long cache_file_checksum; // 0x128
	/* port: where the game state was when it was written (it lies at the
	same offset into the Xbox memory window in every run, so this says where
	that run's window was: game_state_image_accept moves the image's
	addresses from there); 0 in a save from before this was kept */
	unsigned long layout_address; // 0x12C
	long unused[6]; // 0x130
	unsigned long checksum; // 0x148
};

/* ---------- prototypes/GAME_STATE.C */

void game_state_dispose(
	void);
void game_state_initialize_for_new_map(
	void);
void game_state_dispose_from_old_map(
	void);
void game_state_save(
	void);
void game_state_revert(
	void);
/* port: checkpoints saved since the game started (game_state.c) */
unsigned long game_state_port_checkpoints_saved(
	void);
/* port: network co-op's (game_state.c) */
boolean game_state_port_saved_game_valid(
	void);
void game_state_port_restamp_revert_time(
	void);
/* port: how many reverts there have been (player_control.c) */
unsigned long game_state_port_revert_count(
	void);
void game_state_save_to_persistent_storage(
	void);
boolean game_state_test_persistent_storage(
	char *map_name,
	short *difficulty,
	boolean *corrupted);
/* port: takes an image of the game state read from a file, if it is one of
this build's (game_state.c) */
boolean game_state_image_accept(
	void *image,
	long size);

/* port: an image written where the Xbox memory window, and so the game state
in it, lay elsewhere (the Switch puts the window wherever there is room, which
changes from run to run) has its addresses moved to this run's before it is
checked and taken (game_state_image_accept). The game state's own containers
are moved there; what else holds an address is moved by the module that owns
it, in the image, through these. The game's image is at its linked address in
every run, so its addresses (procedures, string literals) stay */
struct game_state_relocation
{
	byte *image;
	/* where the saved game's window began, and how far this run's is from
	it (modulo 2^32) */
	unsigned long window_from;
	unsigned long window_delta;
};

/* where the image holds what this run's game state has at live */
void *game_state_relocation_pointer(
	struct game_state_relocation const *relocation,
	void const *live);
/* the 4 bytes at field, at any alignment: moved to this run's window if they
are an address in the saved game's, else left as they are (NULL, NONE, a
field that holds something else, an address the data was linked at) */
void game_state_relocate(
	struct game_state_relocation const *relocation,
	void *field);
/* the image's element of live (a game state data array), or NULL if it is
free there or past the image's count */
void *game_state_relocation_element(
	struct game_state_relocation const *relocation,
	struct data_array *live,
	long index);
void game_state_save_core(
	const char *name);
boolean game_state_reverted(
	void);
/* port: checked MCC sidecar storage uses the otherwise-unused CPU tail. */
void *game_state_port_cpu_region(unsigned long *used, unsigned long *capacity);
void *game_state_malloc(
	const char *name,
	const char *type,
	long size);
void *game_state_gpu_malloc(
	const char *name,
	const char *type,
	long size);
struct data_array *game_state_data_new(
	const char *name,
	short maximum_count,
	short size);
struct memory_pool *game_state_memory_pool_new(
	const char *name,
	long size);
/* needs lruv_cache types? */
struct lruv_cache *game_state_lruv_cache_new(
	const char *name,
	long page_count,
	long page_size_bits,
	long maximum_block_count,
	void (*delete_block_proc)(long),
	boolean (*locked_block_proc)(long));
/* port: reports a data array gone wrong since its last tick in order
(game_state.c), each game tick */
void game_state_check_data_arrays(
	void);
void game_state_try_and_load_from_persistent_storage(
	void);
void game_state_load_core(
	const char *name);
void game_state_initialize(
	void);

/* ---------- prototypes/GAME_STATE_XBOX.C */

void *game_state_allocate_buffer(
	unsigned long address,
	unsigned long cpu_size,
	unsigned long gpu_size);
void game_state_free_buffer(
	void);
void game_state_create_or_open_file(
	void);
void game_state_close_file(
	void);
boolean game_state_write_to_file(
	void);
boolean game_state_read_from_file(
	void);
boolean game_state_write_core(
	const char *name,
	void *buffer,
	long buffer_size);
boolean game_state_read_core_header(
	const char *name,
	void *header,
	long header_size);
void game_state_read_core(
	const char *name,
	void *buffer,
	long buffer_size);
const char *game_state_get_persistent_storage_filename(
	void);
boolean game_state_read_header_from_persistent_storage(
	void *header,
	unsigned long *header_checksum,
	long header_size,
	long buffer_size,
	boolean *corrupted);
void game_state_write_to_persistent_storage(
	void *buffer,
	unsigned long *header_checksum,
	long header_size,
	long buffer_size);
/* port: the saved game's header alone (every build), then on the native
builds the whole file read once and checked, then taken
(game_state_try_and_load_from_persistent_storage) */
boolean game_state_read_persistent_storage_header(
	void *header,
	long header_size);
#ifndef HALO_XBOX_CONSOLE
/* the block a saved game, a revert or a core is read into, let go (a map
that is not a campaign's, and the end) */
void game_state_image_buffer_release(
	void);
void *game_state_read_persistent_storage_image(
	long checksum_offset,
	long buffer_size);
void game_state_take_persistent_storage_image(
	void *image,
	long buffer_size);
#endif
void game_state_read_from_persistent_storage(
	void *buffer,
	long buffer_size);
void game_state_create_persistent_storage(
	const char *path);

/* ---------- globals */

extern boolean recover_saved_games_hack;

/* ---------- public code */

#endif // __GAME_STATE_H
