/*
UI_OVERLAY_DK.C

The overlay's drawing (port/linux/src/ui_overlay.h) for the deko3d renderer:
the game's ui_overlay.c with its OpenGL part replaced. The gathering is the
game's own, kept line for line (shapes as quads whose fragment shader works
out a rounded rectangle's edge from the distance to it; text as glyphs
packed into an atlas as they are first drawn at a size; the controller's
button icons as quads too), so that the screens the game draws through it
(the game list's Online Games, the Controls screen, the Link Profile panel,
the invite prompt) come out as they do on the desktop.

What differs is below "the renderer's part": the atlas, the icons and the
picture are images of the renderer's texture cache (dk_commands.h's
DK_COMMAND_TEXTURE, their texels sent by rows as xbox_textures_dk.c sends
the text's atlas); the overlay's two shaders are the OpenGL renderer's
program in UAM's dialect, compiled by the host's shader service under
hashes of their text; and Present hands the gathered vertices to the device
(d3d8_dk.c's dk_overlay_draw), which draws them over the back buffer at its
pixels with its own commands, and forgets the state it told the host so the
game's next draw tells it again.

The one change to the gathering is the text's size: the screens' text is
drawn larger for the Switch's own screen (TEXT_SCALE, below), where they
asked for it.

The game's file is built on the Switch in place of this one's twin
(port/switch/build.py's OPENGL_ONLY); a change to the gathering there is a
change to copy here.
*/

#ifdef HALO_GAME_BROWSER

#include "delta.h"
#include "platform.h"
#include "port_config.h"
#include "text_hires.h"
#include "text_shown.h"
#include "dk_commands.h"
#include "dk_overlay.h"
#include "dk_shaders.h"
#include "dk_textures.h"
#include "ui_font.h"
#include "ui_overlay.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* (xinput_sdl.c: the device the player last used: 0 keyboard, 1 Xbox-like,
2 PlayStation, 3 Nintendo) */
int platform_prompt_scheme(void);

/* the controller's button icons (port/assets/prompts, generated with the
fonts by tools/embed_assets.py --fonts): A, B, X, Y, Start, LT, RT, LB, RB,
Back, each ui_prompt_icon_size square, RGBA */
enum
{
	NUMBER_OF_ICONS = 10,
	/* (a quad's radius that marks it as an icon's, or as the picture's) */
	ICON_MARK = -2,
	PICTURE_MARK = -3,
};
extern const int ui_prompt_icon_size;
extern const unsigned int *const ui_prompt_icons[NUMBER_OF_ICONS];

enum
{
	LAYOUT_WIDTH = 640,
	LAYOUT_HEIGHT = 480,
	MAXIMUM_QUADS = 16384,
	ATLAS_SIZE = 2048,
	MAXIMUM_GLYPHS = 4096,
	MAXIMUM_TEXT = 64 * 1024,
	MAXIMUM_TEXTS = 4096,
	MAXIMUM_LAYERS = 6,
};

/* a quad as gathered (layout coordinates) */
struct quad
{
	float x, y, width, height;
	float radius, thickness;
	unsigned int top, bottom;
	/* a glyph's place in the atlas (u0 < 0: a shape) */
	float u0, v0, u1, v1;
	/* (ui_overlay_layer's) */
	int layer;
};

struct vertex
{
	float x, y;
	float u, v;
	float local_x, local_y, half_width, half_height;
	float radius, thickness;
	unsigned char color[4];
};

struct glyph
{
	int font;
	int pixel_size;
	unsigned int codepoint;
	/* its place in the atlas, and from the pen on the baseline (pixels) */
	short atlas_x, atlas_y, width, height, x_offset, y_offset;
	float advance;
};

static struct
{
	int ready, failed;
	/* the renderer's images (the texture cache's ids): the atlas, the icons
	side by side in one, and the picture; the atlas's own copy of its
	coverage, and the rows of it written since they were last sent */
	uint32_t atlas_id, icons_id, picture_id;
	unsigned char *atlas_pixels;
	int atlas_dirty_top, atlas_dirty_bottom;
	/* the shaders' handles, once the host has compiled them */
	uint32_t vertex_shader, pixel_shader;
	/* the picture (ui_overlay_picture): the serial and pixels last given,
	and the serial in the texture */
	int picture_serial, picture_width, picture_height, picture_uploaded;
	unsigned char *picture_pixels;
	/* each icon's drawn columns (from its left, of ui_prompt_icon_size) */
	int icon_left[NUMBER_OF_ICONS], icon_right[NUMBER_OF_ICONS];
	int icons_measured;

	/* the places the game draws its own pictures into (layout coordinates) */
	float cutouts[4][4];
	int cutout_count;

	struct quad quads[MAXIMUM_QUADS];
	int quad_count;
	/* (text is laid out at Present, when the window's scale is known) */
	struct
	{
		int font, align, layer;
		float size, x, y;
		/* its glyphs' tops leaning right by this much of their height (a
		button's italic letter) */
		float skew;
		unsigned int color;
		int offset;
	} texts[MAXIMUM_TEXTS];
	int layer;
	int text_count;
	char text[MAXIMUM_TEXT];
	int text_used;

	struct glyph glyphs[MAXIMUM_GLYPHS];
	int glyph_count;
	int shelf_x, shelf_y, shelf_height;
	float last_scale;

	struct vertex vertices[MAXIMUM_QUADS * 6];
} overlay;

/* ---------- the Switch's text size */

/* The screens' text is sized for a monitor; on the Switch's own screen it
is too small to read at arm's length, so every text, button and logo the
screens ask for is drawn this much larger, in the place it was asked for
(centred where its size was centred: a bigger row's name sits in the row).
Only the public functions scale: the pieces they draw with each other's
sizes are already scaled. The widths they report are of the larger text,
so a screen fitting a name to its room fits the text drawn. */
#define TEXT_SCALE 1.3f

static float scaled(float size)
{
	return size * TEXT_SCALE;
}

/* (the top of the larger text whose middle is where the asked size's was) */
static float scaled_top(float size, float y)
{
	return y - (scaled(size) - size) * 0.5f;
}

/* ---------- the device's buttons */

static const unsigned int button_glyphs[4][NUMBER_OF_UI_BUTTONS] =
{
	/* keyboard: Enter, Backspace, E, Tab, Esc, Q, X, Q, C (the game's keys
	for them, xinput_sdl.c; C is Online Games' Link Profile), Left, Right,
	F1 */
	{ 0xE05E, 0xE038, 0xE05A, 0xE0D1, 0xE062, 0xE0B3, 0xE0E3, 0xE0B3, 0xE046, 0xE020, 0xE022, 0xE067 },
	/* Xbox: A, B, X, Y, menu, LT, RT, LB, RB, -, -, view */
	{ 0xE004, 0xE006, 0xE01E, 0xE020, 0xE014, 0xE047, 0xE04D, 0xE043, 0xE049, 0, 0, 0xE01C },
	/* PlayStation: cross, circle, square, triangle, options, L2, R2, L1, R1,
	-, -, share */
	{ 0xE04B, 0xE041, 0xE051, 0xE053, 0xE009, 0xE07D, 0xE085, 0xE078, 0xE080, 0, 0, 0xE00B },
	/* Nintendo: its east and south buttons are A and B where Xbox's are B
	and A; L and R for both; plus and minus */
	{ 0xE005, 0xE007, 0xE019, 0xE017, 0xE00F, 0xE00B, 0xE013, 0xE00B, 0xE013, 0, 0, 0xE00D },
};

static const int button_fonts[4] =
{
	POSIX_UI_FONT_KEYBOARD, POSIX_UI_FONT_XBOX, POSIX_UI_FONT_PLAYSTATION, POSIX_UI_FONT_NINTENDO,
};

static int scheme(void)
{
	int value = platform_prompt_scheme();

	return value >= 0 && value < 4 ? value : 1;
}

/* the device the buttons are drawn as: the one used last, or the one
input.button_style names (the game's ui_overlay.c's style_scheme; the
keyboard's key caps stay while it was used last). Duke is the Xbox's here:
the deko3d program has no HD buttons. Read again when the settings change */
static int style_scheme(void)
{
	static unsigned long read_at = (unsigned long)-1;
	static int named = -1;
	int device = scheme();

	if (read_at != config_changes())
	{
		const char *value = config_string("input.button_style");

		read_at = config_changes();
		named = !value ? -1 : !strcmp(value, "duke") || !strcmp(value, "xbox") ? 1 :
			!strcmp(value, "playstation") ? 2 : !strcmp(value, "switch") ? 3 : -1;
	}
	return device == 0 || named < 0 ? device : named;
}

/* ---------- gathering */

void ui_overlay_cutout(float x, float y, float width, float height)
{
	if (overlay.cutout_count >= 4)
		return;
	overlay.cutouts[overlay.cutout_count][0] = x;
	overlay.cutouts[overlay.cutout_count][1] = y;
	overlay.cutouts[overlay.cutout_count][2] = x + width;
	overlay.cutouts[overlay.cutout_count][3] = y + height;
	overlay.cutout_count++;
}

int ui_overlay_available(void)
{
	return !overlay.failed;
}

static struct quad *new_quad(void)
{
	struct quad *quad;

	if (overlay.quad_count >= MAXIMUM_QUADS)
		return NULL;
	quad = &overlay.quads[overlay.quad_count++];
	memset(quad, 0, sizeof(*quad));
	quad->u0 = -1.0f;
	quad->layer = overlay.layer;
	return quad;
}

void ui_overlay_layer(int layer)
{
	overlay.layer = layer < 0 ? 0 : layer >= MAXIMUM_LAYERS ? MAXIMUM_LAYERS - 1 : layer;
}

void ui_overlay_gradient(float x, float y, float width, float height, float radius, unsigned int top,
	unsigned int bottom)
{
	struct quad *quad = new_quad();

	if (!quad)
		return;
	quad->x = x;
	quad->y = y;
	quad->width = width;
	quad->height = height;
	quad->radius = radius;
	quad->top = top;
	quad->bottom = bottom;
}

void ui_overlay_rect(float x, float y, float width, float height, float radius, unsigned int color)
{
	ui_overlay_gradient(x, y, width, height, radius, color, color);
}

void ui_overlay_outline(float x, float y, float width, float height, float radius, float thickness,
	unsigned int color)
{
	struct quad *quad = new_quad();

	if (!quad)
		return;
	quad->x = x;
	quad->y = y;
	quad->width = width;
	quad->height = height;
	quad->radius = radius;
	quad->thickness = thickness > 0.0f ? thickness : 1.0f;
	quad->top = quad->bottom = color;
}

static unsigned int next_codepoint(const char **cursor)
{
	const unsigned char *bytes = (const unsigned char *)*cursor;
	unsigned int codepoint;
	int extra;

	if (!*bytes)
		return 0;
	if (bytes[0] < 0x80) { codepoint = bytes[0]; extra = 0; }
	else if ((bytes[0] & 0xE0) == 0xC0) { codepoint = bytes[0] & 0x1F; extra = 1; }
	else if ((bytes[0] & 0xF0) == 0xE0) { codepoint = bytes[0] & 0x0F; extra = 2; }
	else { codepoint = bytes[0] & 0x07; extra = 3; }
	*cursor += 1;
	while (extra-- > 0 && (**cursor & 0xC0) == 0x80)
	{
		codepoint = (codepoint << 6) | (unsigned int)(**cursor & 0x3F);
		*cursor += 1;
	}
	return codepoint;
}

static int posix_font(int font)
{
	switch (font)
	{
	case UI_FONT_BOLD: return POSIX_UI_FONT_BOLD;
	case UI_FONT_MENU: return POSIX_UI_FONT_MENU;
	case UI_FONT_MENU_SMALL: return POSIX_UI_FONT_MENU_SMALL;
	case UI_FONT_TITLE: return POSIX_UI_FONT_TITLE;
	default: return POSIX_UI_FONT_REGULAR;
	}
}

static void forget_glyphs(void);

/* the menus' faces from the player's font files (display.high_res_font,
display.high_res_font_large: text_hires.c), read again when the settings
change; the glyphs drawn before go */
static void player_fonts_check(void)
{
	static unsigned long read_at = (unsigned long)-1;
	static char used[2][1024];
	char paths[2][1024];
	int role;

	if (read_at == config_changes())
		return;
	read_at = config_changes();
	for (role = 0; role < 2; role++)
	{
		int font = role ? POSIX_UI_FONT_MENU : POSIX_UI_FONT_MENU_SMALL;

		text_hires_font_file(role, paths[role], sizeof(paths[role]));
		if (!strcmp(paths[role], used[role]))
			continue;
		snprintf(used[role], sizeof(used[role]), "%s", paths[role]);
		/* (text_hires.c logs a file it cannot read) */
		if (posix_ui_font_use_file(font, paths[role]))
			platform_log("Online Games: %s menu text drawn with %s", role ? "large" : "small", paths[role]);
		forget_glyphs();
	}
}

/* ---------- what the text's lookups answered. The overlay's text is
measured as it is gathered and laid out again at Present, every frame and
on the game thread, and each character asks stb_truetype which face draws
it, how far it advances (with its kerning) and where its glyph is: on the
Switch's cores a page of the Guide's text spent most of a frame on that.
Each answer is kept until the glyphs go (forget_glyphs, which a change of
the player's fonts calls too): an entry of another generation is empty */

enum
{
	FACE_CACHE = 2048,
	ADVANCE_CACHE = 8192,
	GLYPH_SLOTS = 8192, /* (twice MAXIMUM_GLYPHS: the probes stay short) */
};

struct face_entry
{
	unsigned int generation, codepoint;
	int font, face;
};

struct advance_entry
{
	unsigned int generation, codepoint, previous;
	int font;
	float size, advance;
};

static struct face_entry face_cache[FACE_CACHE];
static struct advance_entry advance_cache[ADVANCE_CACHE];
/* the glyphs' places in overlay.glyphs, by font, size and character: the
index plus one, 0 empty; with the generation it was set in */
static unsigned short glyph_slots[GLYPH_SLOTS];
static unsigned int glyph_slot_generations[GLYPH_SLOTS];
static unsigned int cache_generation = 1;

/* (the overlay's own counts, said every few seconds while the atlas fills:
forget_glyphs at a full atlas, the glyphs rasterized, the time in measure
and Present) */
static struct
{
	unsigned int frames, atlas_restarts, rasterized;
	double measure_ms, present_ms;
} overlay_counts;

static double now_ms(void)
{
	struct timespec time;

	clock_gettime(CLOCK_MONOTONIC, &time);
	return (double)time.tv_sec * 1000.0 + (double)time.tv_nsec / 1000000.0;
}

static unsigned int cache_hash(int font, unsigned int a, unsigned int b, unsigned int c)
{
	unsigned int hash = a * 2654435761u ^ b * 40503u ^ c * 2246822519u ^ (unsigned int)font * 3266489917u;

	return hash ^ hash >> 15;
}

static unsigned int float_bits(float value)
{
	unsigned int bits;

	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

/* the font that draws a character: the menus' faces lack most scripts
(players' names), which Noto Sans Bold draws */
static int glyph_font(int font, unsigned int codepoint)
{
	struct face_entry *entry;
	int face = font;

	player_fonts_check();
	entry = &face_cache[cache_hash(font, codepoint, 0, 0) % FACE_CACHE];
	if (entry->generation == cache_generation && entry->codepoint == codepoint && entry->font == font)
		return entry->face;
	if ((font == POSIX_UI_FONT_MENU || font == POSIX_UI_FONT_MENU_SMALL || font == POSIX_UI_FONT_TITLE) &&
		codepoint > ' ' && !posix_ui_font_has(font, codepoint))
	{
		face = POSIX_UI_FONT_BOLD;
	}
	entry->generation = cache_generation;
	entry->codepoint = codepoint;
	entry->font = font;
	entry->face = face;
	return face;
}

/* posix_ui_font_advance's, kept */
static float advance(int font, float size, unsigned int codepoint, unsigned int previous)
{
	struct advance_entry *entry = &advance_cache[cache_hash(font, codepoint, previous, float_bits(size)) % ADVANCE_CACHE];

	if (entry->generation != cache_generation || entry->codepoint != codepoint || entry->previous != previous ||
		entry->font != font || entry->size != size)
	{
		entry->generation = cache_generation;
		entry->codepoint = codepoint;
		entry->previous = previous;
		entry->font = font;
		entry->size = size;
		entry->advance = posix_ui_font_advance(font, size, codepoint, previous);
	}
	return entry->advance;
}

/* a string's width in the layout at a size: measured at the layout's own
scale (Present lays it out again at the window's) */
static float measure(int font, float size, const char *text)
{
	const char *cursor = text;
	unsigned int codepoint, previous = 0;
	int previous_font = -1;
	float width = 0.0f;
	double start = now_ms();

	while ((codepoint = next_codepoint(&cursor)) != 0)
	{
		int face = glyph_font(font, codepoint);

		width += advance(face, size, codepoint, face == previous_font ? previous : 0);
		previous = codepoint;
		previous_font = face;
	}
	overlay_counts.measure_ms += now_ms() - start;
	return width;
}

float ui_overlay_text_width(int font, float size, const char *text)
{
	return text ? measure(posix_font(font), scaled(size), text) : 0.0f;
}

static float add_skewed_text(int font, float size, float x, float y, int align, unsigned int color, float skew,
	const char *text)
{
	int length = (int)strlen(text);
	float width = measure(font, size, text);

	if (overlay.text_count >= MAXIMUM_TEXTS ||
		overlay.text_used + length + 1 > MAXIMUM_TEXT)
	{
		return width;
	}
	overlay.texts[overlay.text_count].font = font;
	overlay.texts[overlay.text_count].align = align;
	overlay.texts[overlay.text_count].size = size;
	overlay.texts[overlay.text_count].x = x;
	overlay.texts[overlay.text_count].y = y;
	overlay.texts[overlay.text_count].color = color;
	overlay.texts[overlay.text_count].layer = overlay.layer;
	overlay.texts[overlay.text_count].skew = skew;
	overlay.texts[overlay.text_count].offset = overlay.text_used;
	memcpy(overlay.text + overlay.text_used, text, (size_t)length + 1);
	overlay.text_used += length + 1;
	overlay.text_count++;
	return width;
}

static float add_text(int font, float size, float x, float y, int align, unsigned int color, const char *text)
{
	return add_skewed_text(font, size, x, y, align, color, 0.0f, text);
}

float ui_overlay_text(int font, float size, float x, float y, int align, unsigned int color, const char *text)
{
	return text && *text ? add_text(posix_font(font), scaled(size), x, scaled_top(size, y), align, color, text) : 0.0f;
}

/* (a color's alpha times a share of it) */
static unsigned int fade(unsigned int color, float share)
{
	float alpha = (float)(color & 0xFF) * share;

	return (color & 0xFFFFFF00) | (unsigned int)(alpha < 0.0f ? 0.0f : alpha > 255.0f ? 255.0f : alpha);
}

float ui_overlay_text_glow(int font, float size, float x, float y, int align, unsigned int color,
	unsigned int glow, const char *text)
{
	/* the glow: the text again, faint, in a ring of offsets around it at two
	distances (quads only, as the menus' glow is a blurred copy) */
	static const float ring[8][2] =
	{
		{ 1.0f, 0.0f }, { -1.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, -1.0f },
		{ 0.7f, 0.7f }, { -0.7f, 0.7f }, { 0.7f, -0.7f }, { -0.7f, -0.7f },
	};
	float spread;
	int face = posix_font(font);
	int index;

	if (!text || !*text)
		return 0.0f;
	y = scaled_top(size, y);
	size = scaled(size);
	spread = size * 0.06f > 0.6f ? size * 0.06f : 0.6f;
	/* (the drop shadow, a unit down and right) */
	add_text(face, size, x + 0.8f, y + 1.0f, align, fade(0x000000FF, (float)(color & 0xFF) / 255.0f * 0.7f), text);
	/* (no glow: the shadow alone) */
	for (index = 0; index < 8 && (glow & 0xFF); index++)
	{
		add_text(face, size, x + ring[index][0] * spread * 2.0f, y + ring[index][1] * spread * 2.0f, align,
			fade(glow, 0.10f), text);
		add_text(face, size, x + ring[index][0] * spread, y + ring[index][1] * spread, align, fade(glow, 0.16f), text);
	}
	return add_text(face, size, x, y, align, color, text);
}

/* ---------- the Xbox menus' pieces */

void ui_overlay_panel(float x, float y, float width, float height, int lit)
{
	float radius = 7.0f;
	int ring;

	/* (lit: an outer glow, fading out from the edge) */
	if (lit)
	{
		for (ring = 1; ring <= 4; ring++)
		{
			ui_overlay_outline(x - ring, y - ring, width + 2 * ring, height + 2 * ring, radius + ring, 1.0f,
				fade(0x3D8BFFFF, 0.28f / (float)ring));
		}
	}
	ui_overlay_gradient(x, y, width, height, radius, lit ? 0x0B2A5EF0 : 0x0A2350B8, lit ? 0x061740F4 : 0x04102AC8);
	/* the faint inner glow, along the inside of the edge */
	for (ring = 1; ring <= 3; ring++)
	{
		ui_overlay_outline(x + ring, y + ring, width - 2 * ring, height - 2 * ring, radius - ring, 1.0f,
			fade(0x3D8BFFFF, (lit ? 0.16f : 0.10f) / (float)ring));
	}
	ui_overlay_outline(x, y, width, height, radius, 1.0f, lit ? 0x4F9DFFFF : 0x2F6DD0D0);
}

void ui_overlay_band(float left, float right, float top, float bottom)
{
	ui_overlay_gradient(left, top, right - left, bottom - top, 0, 0x0A2A6A70, 0x04153A80);
	/* the rule: bright, with a faint glow above and below */
	ui_overlay_rect(left, top - 2.0f, right - left, 2.0f, 0, 0x3D8BFF30);
	ui_overlay_rect(left, top + 1.0f, right - left, 2.0f, 0, 0x3D8BFF30);
	ui_overlay_rect(left, top - 0.5f, right - left, 1.5f, 0, 0x4F9DFFFF);
}

void ui_overlay_prompt_bar(float left, float right, float top, float bottom)
{
	ui_overlay_gradient(left, top, right - left, bottom - top, 0, 0x000000D0, 0x000000B0);
	ui_overlay_rect(left, top - 2.0f, right - left, 2.0f, 0, 0x3D8BFF30);
	ui_overlay_rect(left, top - 0.5f, right - left, 1.5f, 0, 0x4F9DFFFF);
}

static int utf8(unsigned int codepoint, char *out)
{
	out[0] = (char)(0xE0 | (codepoint >> 12));
	out[1] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
	out[2] = (char)(0x80 | (codepoint & 0x3F));
	out[3] = 0;
	return 3;
}

/* how each device's buttons are drawn: an Xbox-like pad's by its icons
(draw_icon; the d-pad's as a pill), a Nintendo pad's face buttons as grey
balls with its own letters, a PlayStation pad's by Kenney's glyphs, the
other buttons as dark pills with a label, the keyboard's as light key caps */
static const char *const pill_labels[4][NUMBER_OF_UI_BUTTONS] =
{
	/* (the keyboard's keys for them: xinput_sdl.c; C is Online Games' Link
	Profile, F1 Back) */
	{ "ENTER", "BKSP", "E", "TAB", "ESC", "Q", "X", "Q", "C", "\xE2\x86\x90", "\xE2\x86\x92", "F1" },
	{ "A", "B", "X", "Y", "START", "LT", "RT", "LB", "RB", "\xE2\x80\xB9", "\xE2\x80\xBA", "BACK" },
	{ "", "", "", "", "OPTIONS", "L2", "R2", "L1", "R1", "\xE2\x80\xB9", "\xE2\x80\xBA", "SHARE" },
	/* (Nintendo's south and east are B and A where the Xbox's are A and B,
	its west and north Y and X) */
	{ "B", "A", "Y", "X", "+", "ZL", "ZR", "L", "R", "\xE2\x80\xB9", "\xE2\x80\xBA", "\xE2\x88\x92" },
};

/* a pill's or key cap's label: the d-pad's arrows only if a face draws them
(the menus' face, else Noto Sans Bold: glyph_font), else "\u2039" and
"\u203A", else "<" and ">", never a blank cap */
static const char *pill_label(int device, int button)
{
	static const unsigned int arrows[2][3] = { { 0x2190, 0x2039, '<' }, { 0x2192, 0x203A, '>' } };
	static const char *const texts[2][3] = { { "\xE2\x86\x90", "\xE2\x80\xB9", "<" },
		{ "\xE2\x86\x92", "\xE2\x80\xBA", ">" } };
	int side, choice;

	if (button != UI_BUTTON_DPAD_LEFT && button != UI_BUTTON_DPAD_RIGHT)
		return pill_labels[device][button];
	side = button == UI_BUTTON_DPAD_RIGHT;
	/* (the label's own first: the keyboard's arrow keys, the pads' chevrons) */
	choice = device == 0 ? 0 : 1;
	for (; choice < 2; choice++)
	{
		if (posix_ui_font_has(POSIX_UI_FONT_MENU, arrows[side][choice]) ||
			posix_ui_font_has(POSIX_UI_FONT_BOLD, arrows[side][choice]))
		{
			return texts[side][choice];
		}
	}
	return texts[side][2];
}

/* the Xbox's face buttons' colors, lit at the top and deep at the bottom */
static const unsigned int face_colors[4][2] =
{
	{ 0x9BE57AFF, 0x2C8A1CFF }, /* A green */
	{ 0xFF8A7AFF, 0xB0201CFF }, /* B red */
	{ 0x8FB4FFFF, 0x2448B8FF }, /* X blue */
	{ 0xFFE680FF, 0xC48A0CFF }, /* Y yellow */
};

/* (whether the device's Kenney font has the button) */
static int kenney_glyph(int device, int button)
{
	return button_glyphs[device][button] && posix_ui_font_has(button_fonts[device], button_glyphs[device][button]);
}

/* the icon of a button (an Xbox-like pad's), or -1: the d-pad has none */
static int button_icon(int button)
{
	return button >= UI_BUTTON_A && button <= UI_BUTTON_RIGHT_SHOULDER ? button :
		button == UI_BUTTON_BACK ? 9 : -1;
}

/* the columns an icon draws (its pixels' alpha), measured once */
static void measure_icons(void)
{
	int icon, size = ui_prompt_icon_size;

	if (overlay.icons_measured)
		return;
	for (icon = 0; icon < NUMBER_OF_ICONS; icon++)
	{
		const unsigned char *pixels = (const unsigned char *)ui_prompt_icons[icon];
		int x, y, left = size, right = 0;

		for (y = 0; y < size; y++)
		{
			for (x = 0; x < size; x++)
			{
				if (pixels[(y * size + x) * 4 + 3] > 8)
				{
					left = x < left ? x : left;
					right = x + 1 > right ? x + 1 : right;
				}
			}
		}
		overlay.icon_left[icon] = right > left ? left : 0;
		overlay.icon_right[icon] = right > left ? right : size;
	}
	overlay.icons_measured = 1;
}

/* an icon's width at a size (the square's height), its drawn columns */
static float icon_width(int icon, float size)
{
	measure_icons();
	return size * (float)(overlay.icon_right[icon] - overlay.icon_left[icon]) / (float)ui_prompt_icon_size;
}

static float draw_icon(int icon, float size, float x, float y, unsigned int color)
{
	struct quad *quad = new_quad();
	float width = icon_width(icon, size);

	if (!quad)
		return width;
	quad->x = x;
	quad->y = y;
	quad->width = width;
	quad->height = size;
	quad->radius = ICON_MARK;
	quad->thickness = (float)icon;
	quad->top = quad->bottom = color;
	quad->u0 = (float)overlay.icon_left[icon] / (float)ui_prompt_icon_size;
	quad->u1 = (float)overlay.icon_right[icon] / (float)ui_prompt_icon_size;
	quad->v0 = 0.0f;
	quad->v1 = 1.0f;
	return width;
}

void ui_overlay_picture(int serial, const unsigned char *pixels, int width, int height, float x, float y,
	float draw_width, float draw_height, unsigned int color)
{
	struct quad *quad;

	if (!serial || !pixels || width <= 0 || height <= 0)
		return;
	if (serial != overlay.picture_serial)
	{
		unsigned char *copy = malloc((size_t)width * (size_t)height * 4);

		if (!copy)
			return;
		memcpy(copy, pixels, (size_t)width * (size_t)height * 4);
		free(overlay.picture_pixels);
		overlay.picture_pixels = copy;
		overlay.picture_width = width;
		overlay.picture_height = height;
		overlay.picture_serial = serial;
	}
	quad = new_quad();
	if (!quad)
		return;
	quad->x = x;
	quad->y = y;
	quad->width = draw_width;
	quad->height = draw_height;
	quad->radius = PICTURE_MARK;
	quad->top = quad->bottom = color;
	quad->u0 = 0.0f;
	quad->v0 = 0.0f;
	quad->u1 = 1.0f;
	quad->v1 = 1.0f;
}

static int face_button(int button)
{
	return button >= UI_BUTTON_A && button <= UI_BUTTON_Y;
}

/* (a pill's or a key cap's label size, and its room around the label) */
static float pill_text_size(float size)
{
	return size * 0.52f;
}

static float pill_width(const char *label, float size)
{
	float width = measure(POSIX_UI_FONT_MENU, pill_text_size(size), label) + size * 0.6f;

	return width > size * 1.3f ? width : size * 1.3f;
}

/* ui_overlay_set_confirm_swap's (the game's ui_overlay.c): the Guide's A
and B drawn swapped, for its CONFIRM BUTTON: RIGHT (delta.confirm_button) */
static int confirm_swap;

void ui_overlay_set_confirm_swap(int swap)
{
	confirm_swap = swap != 0;
}

/* (xinput_sdl.c's: the Switch's menus take the right face button as A and
the bottom one as B, controls.nintendo_menu_buttons) */
int platform_menu_buttons_swapped(void);

/* the button a prompt's A or B is pressed with (the keyboard's keys stay):
the Guide's CONFIRM BUTTON while it draws, or the menus' swap, which is off
while the Guide has the input */
static int confirm_button(int button)
{
	if (!(confirm_swap || platform_menu_buttons_swapped()) || scheme() == 0)
		return button;
	return button == UI_BUTTON_A ? UI_BUTTON_B : button == UI_BUTTON_B ? UI_BUTTON_A : button;
}

float ui_overlay_button_width(int button, float size)
{
	int device = style_scheme();
	char text[4];

	if (button < 0 || button >= NUMBER_OF_UI_BUTTONS)
		return 0.0f;
	button = confirm_button(button);
	size = scaled(size);
	/* (an Xbox-like pad's: its icon) */
	if (device == 1 && button_icon(button) >= 0)
		return icon_width(button_icon(button), size);
	if (device != 0 && face_button(button))
	{
		/* (a PlayStation pad's: Kenney's shape, as wide as it draws) */
		if (device == 2 && kenney_glyph(device, button))
		{
			utf8(button_glyphs[device][button], text);
			return measure(button_fonts[device], size, text);
		}
		return size;
	}
	return pill_width(pill_label(device, button), size);
}

float ui_overlay_button(int button, float size, float x, float y, unsigned int color)
{
	int device = style_scheme();
	float share = (float)(color & 0xFF) / 255.0f;
	const char *label;
	char text[4];

	if (button < 0 || button >= NUMBER_OF_UI_BUTTONS)
		return 0.0f;
	button = confirm_button(button);
	y = scaled_top(size, y);
	size = scaled(size);
	label = pill_label(device, button);
	/* an Xbox-like pad's buttons: their icons (snapchipper's) */
	if (device == 1 && button_icon(button) >= 0)
		return draw_icon(button_icon(button), size, x, y, fade(0xFFFFFFFF, share));
	if (device != 0 && face_button(button))
	{
		float diameter = size * 0.96f, inset = (size - diameter) * 0.5f;
		float letter = size * 0.66f;
		unsigned int top = device == 3 ? 0xD4D8E0FF : face_colors[button][0];
		unsigned int bottom = device == 3 ? 0x50565FFF : face_colors[button][1];

		if (device == 2 && kenney_glyph(device, button))
		{
			utf8(button_glyphs[device][button], text);
			return add_text(button_fonts[device], size, x, y, UI_ALIGN_LEFT, fade(0xFFFFFFFF, share), text);
		}
		/* a glossy ball: its color from lit to deep, a dark rim, a sheen on
		its upper half, and its letter in white, leaning as the Xbox's */
		ui_overlay_rect(x + inset, y + inset + size * 0.05f, diameter, diameter, diameter * 0.5f, fade(0x00000060, share));
		ui_overlay_gradient(x + inset, y + inset, diameter, diameter, diameter * 0.5f, fade(top, share), fade(bottom, share));
		ui_overlay_gradient(x + inset + diameter * 0.16f, y + inset + diameter * 0.06f, diameter * 0.68f, diameter * 0.42f,
			diameter * 0.21f, fade(0xFFFFFF70, share), fade(0xFFFFFF08, share));
		ui_overlay_outline(x + inset, y + inset, diameter, diameter, diameter * 0.5f, 0.75f, fade(0x00000070, share));
		add_skewed_text(POSIX_UI_FONT_MENU, letter, x + size * 0.5f + 0.4f, y + (size - letter) * 0.5f + 0.9f,
			UI_ALIGN_CENTER, fade(0x00000080, share), device == 1 ? 0.2f : 0.0f, label);
		add_skewed_text(POSIX_UI_FONT_MENU, letter, x + size * 0.5f, y + (size - letter) * 0.5f + 0.3f, UI_ALIGN_CENTER,
			fade(0xFFFFFFFF, share), device == 1 ? 0.2f : 0.0f, label);
		return size;
	}
	{
		/* a pill (a pad's other buttons) or a key cap (the keyboard's): its
		label in the menus' face */
		float width = pill_width(label, size);
		float height = size * 0.78f, top_y = y + (size - height) * 0.5f;
		float label_size = pill_text_size(size);
		int key = device == 0;

		ui_overlay_rect(x, top_y + size * 0.06f, width, height, height * (key ? 0.22f : 0.45f), fade(0x00000070, share));
		ui_overlay_gradient(x, top_y, width, height, height * (key ? 0.22f : 0.45f),
			fade(key ? 0xF2F5FAFF : 0x5A606BFF, share), fade(key ? 0xA9B3C2FF : 0x16191FFF, share));
		ui_overlay_outline(x, top_y, width, height, height * (key ? 0.22f : 0.45f), 0.75f,
			fade(key ? 0x5F6B7DFF : 0x9AA3B0A0, share));
		add_text(POSIX_UI_FONT_MENU, label_size, x + width * 0.5f, top_y + (height - label_size) * 0.5f + 0.2f,
			UI_ALIGN_CENTER, fade(key ? 0x1A2230FF : 0xFFFFFFFF, share), label);
		return width;
	}
}

/* ---------- the Guide's pieces (the game's ui_overlay.c): the keyboard's
own key caps, and the plasma, drawn here as its tint alone (the deko3d
program has no noise map yet) */

int ui_overlay_keyboard(void)
{
	return scheme() == 0;
}

/* the device the prompts are drawn for (halo_prompt_schemes.h's: 0 the
keyboard, then the pads), so that the Guide's words name its buttons as
their glyphs show them: style_scheme's, as the buttons are drawn */
int ui_overlay_prompt_scheme(void)
{
	return style_scheme();
}

float ui_overlay_key_width(const char *label, float size)
{
	return pill_width(label ? label : "", size);
}

float ui_overlay_key(const char *label, float size, float x, float y, unsigned int color)
{
	float share = (float)(color & 0xFF) / 255.0f;
	float width = pill_width(label ? label : "", size);
	float height = size * 0.78f, top_y = y + (size - height) * 0.5f;
	float label_size = pill_text_size(size);

	ui_overlay_rect(x, top_y + size * 0.06f, width, height, height * 0.22f, fade(0x00000070, share));
	ui_overlay_gradient(x, top_y, width, height, height * 0.22f, fade(0xF2F5FAFF, share), fade(0xA9B3C2FF, share));
	ui_overlay_outline(x, top_y, width, height, height * 0.22f, 0.75f, fade(0x5F6B7DFF, share));
	add_text(POSIX_UI_FONT_MENU, label_size, x + width * 0.5f, top_y + (height - label_size) * 0.5f + 0.2f,
		UI_ALIGN_CENTER, fade(0x1A2230FF, share), label ? label : "");
	return width;
}

void ui_overlay_plasma(float x, float y, float width, float height, float radius, unsigned int color,
	unsigned int time)
{
	(void)time;
	ui_overlay_rect(x, y, width, height, radius, color);
}

void ui_overlay_plasma_source(int serial, const unsigned char *pixels, int width, int height)
{
	(void)serial;
	(void)pixels;
	(void)width;
	(void)height;
}

int ui_overlay_plasma_from_texture(const void *hardware_format)
{
	(void)hardware_format;
	return 0;
}

/* ---------- names, prompts and medals the game's screens ask for */

/* (text_shown.h's question: whether a font, the context, draws a character,
itself or through the face that stands in for it: glyph_font) */
static int font_has(void *context, unsigned int codepoint)
{
	int font = (int)(intptr_t)context;

	return codepoint <= ' ' || posix_ui_font_has(glyph_font(font, codepoint), codepoint);
}

int ui_overlay_text_shown(int font, const char *text, char *out, int size)
{
	return text_shown(text, font_has, (void *)(intptr_t)posix_font(font), out, size);
}

void ui_overlay_name_shown(int font, const char *name, char *out, int size)
{
	text_shown_name(name, font_has, (void *)(intptr_t)posix_font(font), out, size);
}

/* (a game's prompts drawn as the menus' are: the flat HUD buttons are the
OpenGL overlay's art) */
float ui_overlay_hud_button(int button, float size, float x, float y, unsigned int color)
{
	return ui_overlay_button(button, size, x, y, color);
}

float ui_overlay_hud_button_width(int button, float size)
{
	return ui_overlay_button_width(button, size);
}

/* (no medal icons: the HUD's medals are lines of its messages, as on a
build without HALO_MEDAL_ICONS) */
void ui_overlay_medal(int medal, float x, float y, float size, unsigned int color)
{
	(void)medal;
	(void)x;
	(void)y;
	(void)size;
	(void)color;
}

int ui_overlay_medals_available(void)
{
	return 0;
}

/* (the plasma is its tint alone here: its threads have no color to take) */
void ui_overlay_plasma_thread(unsigned int color)
{
	(void)color;
}

/* (no cellwall under deko3d: 0, and the caller draws its plain backdrop, as
on OpenGL ES 2) */
int ui_overlay_cellwall(float x, float y, float width, float height, const float motion[4], unsigned int side,
	unsigned int front, unsigned int fill)
{
	(void)x;
	(void)y;
	(void)width;
	(void)height;
	(void)motion;
	(void)side;
	(void)front;
	(void)fill;
	return 0;
}

/* ---------- the platforms' logos */

/* (platform_icons.ttf: one logo per platform of delta.h's registry, at
U+E100 plus the platform's number; a platform without a logo in the font,
and unknown, draw nothing) */
#define PLATFORM_GLYPH_BASE 0xE100

int ui_overlay_platform(int platform, float size, float x, float y, unsigned int color, int shadow)
{
	char text[4];
	unsigned int glyph = PLATFORM_GLYPH_BASE + (unsigned int)platform;

	if (platform <= 0 || platform >= NUMBER_OF_DELTA_PLATFORMS || !posix_ui_font_has(POSIX_UI_FONT_PLATFORMS, glyph))
		return 0;
	y = scaled_top(size, y);
	size = scaled(size);
	utf8(glyph, text);
	if (shadow)
		add_text(POSIX_UI_FONT_PLATFORMS, size, x + 0.8f, y + 1.0f, UI_ALIGN_CENTER,
			fade(0x000000FF, (float)(color & 0xFF) / 255.0f * 0.7f), text);
	add_text(POSIX_UI_FONT_PLATFORMS, size, x, y, UI_ALIGN_CENTER, color, text);
	return 1;
}

/* ---------- the renderer's part (deko3d: port/switch/guest/d3d8_dk.c) */

/* the host's shader service (dk_shaders.c declares these too) */
uint32_t host_dk_shader_find(uint32_t stage, uint64_t hash, uint32_t state_out);
void host_dk_shader_compile(uint32_t stage, uint64_t hash, uint32_t glsl, uint32_t glsl_size, uint32_t priority);

/* raised by a change to either shader's text, so that the cache on the
card compiles it again (its hash is of the text and this) */
#define OVERLAY_SHADER_VERSION 1

/* the OpenGL renderer's program, in UAM's dialect (nv2a_vsh_dk.c, "What
UAM wants"): the scale from window pixels to clip space in
vertex_parameters' viewport_scale (binding 1 of the vertex stage, as the
game's shaders have it), the cutouts and the window's height in
pixel_parameters' ps_c0 (binding 0 of the fragment stage), the three images
at the texture bindings. The icons are side by side in one image, an icon
in each tenth of it; the atlas is white with the glyph's coverage as its
alpha (as the text's atlas is, xbox_textures_dk.c). The device's origin is
the upper left (host_dk.c), so clip y is 1 at the window's top and
gl_FragCoord counts from it. */
static const char vertex_source[] =
	"#version 460\n"
	"layout(std140, binding = 1) uniform vertex_parameters\n"
	"{\n"
	"\tvec4 viewport_scale;\n"
	"\tvec4 viewport_offset;\n"
	"\tvec4 point_and_screen;\n"
	"};\n"
	"layout(location = 0) in vec2 position;\n"
	"layout(location = 1) in vec2 texture_coordinate;\n"
	"layout(location = 2) in vec4 shape;\n"
	"layout(location = 3) in vec2 edge;\n"
	"layout(location = 4) in vec4 color;\n"
	"layout(location = 0) out vec2 v_texture_coordinate;\n"
	"layout(location = 1) out vec4 v_shape;\n"
	"layout(location = 2) out vec2 v_edge;\n"
	"layout(location = 3) out vec4 v_color;\n"
	"void main()\n"
	"{\n"
	"\tv_texture_coordinate = texture_coordinate;\n"
	"\tv_shape = shape;\n"
	"\tv_edge = edge;\n"
	"\tv_color = color;\n"
	"\tgl_Position = vec4(position * viewport_scale.xy - vec2(1.0, -1.0), 0.0, 1.0);\n"
	"}\n";
static const char fragment_source[] =
	"#version 460\n"
	"layout(std140, binding = 0) uniform pixel_parameters\n"
	"{\n"
	"\tvec4 ps_c0[8];\n"
	"};\n"
	"layout(location = 0) in vec2 v_texture_coordinate;\n"
	"layout(location = 1) in vec4 v_shape;\n"
	"layout(location = 2) in vec2 v_edge;\n"
	"layout(location = 3) in vec4 v_color;\n"
	"layout(binding = 0) uniform sampler2D atlas;\n"
	"layout(binding = 1) uniform sampler2D icons;\n"
	"layout(binding = 2) uniform sampler2D picture;\n"
	"layout(location = 0) out vec4 fragment_color;\n"
	"void main()\n"
	"{\n"
	"\tfloat alpha;\n"
	/* (the game's own pictures show through: x0, y0, x1, y1 in window pixels
	from the top) */
	"\tvec2 p = gl_FragCoord.xy;\n"
	"\tfor (int i = 0; i < 4; i++)\n"
	"\t\tif (p.x >= ps_c0[i].x && p.y >= ps_c0[i].y && p.x < ps_c0[i].z && p.y < ps_c0[i].w)\n"
	"\t\t\tdiscard;\n"
	/* the picture */
	"\tif (v_edge.x < -2.5)\n"
	"\t{\n"
	"\t\tfragment_color = texture(picture, v_texture_coordinate) * v_color;\n"
	"\t\treturn;\n"
	"\t}\n"
	/* an icon (premultiplied: its color undone after filtering) */
	"\tif (v_edge.x < -1.5)\n"
	"\t{\n"
	"\t\tvec4 texel = texture(icons, vec2((v_shape.x + v_texture_coordinate.x) / 10.0, v_texture_coordinate.y));\n"
	"\t\tfragment_color = vec4(texel.rgb / max(texel.a, 0.001), texel.a) * v_color;\n"
	"\t\treturn;\n"
	"\t}\n"
	"\tif (v_texture_coordinate.x >= 0.0)\n"
	"\t\talpha = texture(atlas, v_texture_coordinate).a;\n"
	"\telse\n"
	"\t{\n"
	/* the rounded rectangle's distance: shape.xy the point from its middle,
	shape.zw its half size, edge.x the corners' radius, edge.y the outline's
	thickness (0: filled) */
	"\t\tvec2 q = abs(v_shape.xy) - v_shape.zw + vec2(v_edge.x);\n"
	"\t\tfloat d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - v_edge.x;\n"
	"\t\talpha = clamp(0.5 - d, 0.0, 1.0);\n"
	"\t\tif (v_edge.y > 0.0)\n"
	"\t\t\talpha *= clamp(d + v_edge.y + 0.5, 0.0, 1.0);\n"
	"\t}\n"
	"\tfragment_color = vec4(v_color.rgb, v_color.a * alpha);\n"
	"}\n";

/* a shader's handle, once the host has it: asked for by the hash of its
text, and compiled from the text when the host does not know it (a few
frames: the overlay waits, drawing nothing) */
static uint32_t shader_handle(int stage, const char *source, uint32_t *cached)
{
	uint32_t version = OVERLAY_SHADER_VERSION;
	uint32_t state = 0, handle;
	uint64_t hash;

	if (*cached)
		return *cached;
	hash = dk_shader_hash_mix(dk_shader_hash_init(), source, strlen(source));
	hash = dk_shader_hash_mix(hash, &version, sizeof(version));
	handle = host_dk_shader_find((uint32_t)stage, hash, (uint32_t)(uintptr_t)&state);
	if (handle)
	{
		*cached = handle;
		return handle;
	}
	if (state != 1)
		host_dk_shader_compile((uint32_t)stage, hash, (uint32_t)(uintptr_t)source, (uint32_t)strlen(source),
			DK_SHADER_PRIORITY_DRAW);
	return 0;
}

/* the texture cache's commands, as xbox_textures_dk.c writes them: a 2D
BGRA image of one level, its texels left for the rows; and rows of it from a
buffer of the overlay's, freed once the stream is handed over */
#define ROWS_PIECE_BYTES (1024 * 1024)

static void image_make(uint32_t id, unsigned long width, unsigned long height)
{
	struct dk_command_texture *command = dk_stream_command(DK_COMMAND_TEXTURE, sizeof(*command));

	command->id = id;
	command->kind = DK_TEXTURE_2D;
	command->format = DK_TEXTURE_BGRA;
	command->width = (uint32_t)width;
	command->height = (uint32_t)height;
	command->depth = 1;
	command->levels = 1;
	command->source = 0;
	command->face_bytes = 0;
	command->source_bytes = 0;
	command->swizzle = 0;
}

static void rows_send(uint32_t id, unsigned long width, unsigned long top, unsigned long rows, unsigned char *buffer)
{
	struct dk_command_texture_rows *command = dk_stream_command(DK_COMMAND_TEXTURE_ROWS, sizeof(*command));

	command->id = id;
	command->level = 0;
	command->top = (uint32_t)top;
	command->rows = (uint32_t)rows;
	command->source = (uint32_t)(uintptr_t)buffer;
	command->source_bytes = (uint32_t)(rows * width * 4);
	dk_stream_free_after_handover(buffer, rows * width * 4);
}

/* BGRA texels of an image, sent a piece at a time (from: the texels, in the
order given by the caller's convert) */
static int rows_send_pieces(uint32_t id, unsigned long width, unsigned long height,
	void (*convert)(unsigned char *to, unsigned long top, unsigned long rows, unsigned long width))
{
	unsigned long piece = ROWS_PIECE_BYTES / (width * 4), top;

	if (!piece)
		return 0;
	for (top = 0; top < height; top += piece)
	{
		unsigned long rows = height - top < piece ? height - top : piece;
		unsigned char *buffer = malloc(rows * width * 4);

		if (!buffer)
			return 0;
		convert(buffer, top, rows, width);
		rows_send(id, width, top, rows, buffer);
	}
	return 1;
}

/* the atlas's rows: white, the coverage as alpha */
static void atlas_rows(unsigned char *to, unsigned long top, unsigned long rows, unsigned long width)
{
	unsigned long index;
	const unsigned char *from = overlay.atlas_pixels + top * ATLAS_SIZE;

	(void)width;
	for (index = 0; index < rows * ATLAS_SIZE; index++)
	{
		to[index * 4 + 0] = to[index * 4 + 1] = to[index * 4 + 2] = 255;
		to[index * 4 + 3] = from[index];
	}
}

/* the icons' rows: each icon's row in turn, premultiplied (so that its
filtering keeps no dark fringe), blue first */
static void icons_rows(unsigned char *to, unsigned long top, unsigned long rows, unsigned long width)
{
	unsigned long size = (unsigned long)ui_prompt_icon_size, row, icon, x;

	(void)width;
	for (row = 0; row < rows; row++)
	{
		for (icon = 0; icon < NUMBER_OF_ICONS; icon++)
		{
			const unsigned char *from = (const unsigned char *)ui_prompt_icons[icon] + (top + row) * size * 4;
			unsigned char *out = to + (row * size * NUMBER_OF_ICONS + icon * size) * 4;

			for (x = 0; x < size; x++)
			{
				unsigned int alpha = from[x * 4 + 3];

				out[x * 4 + 0] = (unsigned char)(from[x * 4 + 2] * alpha / 255);
				out[x * 4 + 1] = (unsigned char)(from[x * 4 + 1] * alpha / 255);
				out[x * 4 + 2] = (unsigned char)(from[x * 4 + 0] * alpha / 255);
				out[x * 4 + 3] = (unsigned char)alpha;
			}
		}
	}
}

/* the picture's rows: the game's RGBA bytes, blue first */
static void picture_rows(unsigned char *to, unsigned long top, unsigned long rows, unsigned long width)
{
	const unsigned char *from = overlay.picture_pixels + top * width * 4;
	unsigned long index;

	for (index = 0; index < rows * width; index++)
	{
		to[index * 4 + 0] = from[index * 4 + 2];
		to[index * 4 + 1] = from[index * 4 + 1];
		to[index * 4 + 2] = from[index * 4 + 0];
		to[index * 4 + 3] = from[index * 4 + 3];
	}
}

static int set_up(void)
{
	if (overlay.ready || overlay.failed)
		return overlay.ready;
	overlay.atlas_pixels = calloc((size_t)ATLAS_SIZE * ATLAS_SIZE, 1);
	overlay.atlas_id = dk_texture_id_reserve();
	overlay.icons_id = dk_texture_id_reserve();
	overlay.picture_id = dk_texture_id_reserve();
	if (!overlay.atlas_pixels || !overlay.atlas_id || !overlay.icons_id || !overlay.picture_id)
	{
		platform_log("overlay: no memory or image numbers for it; the online screens will not draw");
		overlay.failed = 1;
		return 0;
	}
	/* (the atlas all clear: glyphs keep away from 0, 0) */
	image_make(overlay.atlas_id, ATLAS_SIZE, ATLAS_SIZE);
	overlay.atlas_dirty_top = 0;
	overlay.atlas_dirty_bottom = 2;
	image_make(overlay.icons_id, (unsigned long)ui_prompt_icon_size * NUMBER_OF_ICONS, (unsigned long)ui_prompt_icon_size);
	if (!rows_send_pieces(overlay.icons_id, (unsigned long)ui_prompt_icon_size * NUMBER_OF_ICONS,
		(unsigned long)ui_prompt_icon_size, icons_rows))
	{
		overlay.failed = 1;
		return 0;
	}
	/* (the picture's image: made when a picture is given) */
	overlay.shelf_x = overlay.shelf_y = 2;
	overlay.ready = 1;
	return 1;
}

/* the atlas's rows written since they were last sent, and the picture if a
new one was given, sent before the frame's draw */
static void images_flush(void)
{
	if (overlay.atlas_dirty_bottom > overlay.atlas_dirty_top)
	{
		unsigned long top = (unsigned long)overlay.atlas_dirty_top;
		unsigned long rows = (unsigned long)(overlay.atlas_dirty_bottom - overlay.atlas_dirty_top);
		unsigned long piece = ROWS_PIECE_BYTES / (ATLAS_SIZE * 4);

		while (rows)
		{
			unsigned long count = rows < piece ? rows : piece;
			unsigned char *buffer = malloc(count * ATLAS_SIZE * 4);

			if (!buffer)
				break;
			atlas_rows(buffer, top, count, ATLAS_SIZE);
			rows_send(overlay.atlas_id, ATLAS_SIZE, top, count, buffer);
			top += count;
			rows -= count;
		}
		overlay.atlas_dirty_top = ATLAS_SIZE;
		overlay.atlas_dirty_bottom = 0;
	}
	if (overlay.picture_serial != overlay.picture_uploaded && overlay.picture_pixels)
	{
		/* (a new shape makes the image again) */
		image_make(overlay.picture_id, (unsigned long)overlay.picture_width, (unsigned long)overlay.picture_height);
		rows_send_pieces(overlay.picture_id, (unsigned long)overlay.picture_width, (unsigned long)overlay.picture_height,
			picture_rows);
		overlay.picture_uploaded = overlay.picture_serial;
	}
}

/* a glyph at a pixel size, packed into the atlas the first time (NULL: the
atlas is full; it starts over at the next frame) */
static struct glyph *glyph(int font, int pixel_size, unsigned int codepoint, int *atlas_full)
{
	struct glyph *entry;
	unsigned char *bitmap;
	int width, height, x_offset, y_offset;
	unsigned int slot = cache_hash(font, codepoint, (unsigned int)pixel_size, 0) % GLYPH_SLOTS;

	for (;; slot = (slot + 1) % GLYPH_SLOTS)
	{
		if (glyph_slot_generations[slot] != cache_generation || !glyph_slots[slot])
			break;
		entry = &overlay.glyphs[glyph_slots[slot] - 1];
		if (entry->codepoint == codepoint && entry->pixel_size == pixel_size && entry->font == font)
			return entry;
	}
	if (overlay.glyph_count >= MAXIMUM_GLYPHS)
	{
		*atlas_full = 1;
		return NULL;
	}
	bitmap = posix_ui_font_glyph(font, (float)pixel_size, codepoint, &width, &height, &x_offset, &y_offset);
	if (width > 0 && height > 0)
	{
		if (overlay.shelf_x + width + 2 > ATLAS_SIZE)
		{
			overlay.shelf_x = 2;
			overlay.shelf_y += overlay.shelf_height + 2;
			overlay.shelf_height = 0;
		}
		if (overlay.shelf_y + height + 2 > ATLAS_SIZE)
		{
			posix_ui_font_free(bitmap);
			*atlas_full = 1;
			return NULL;
		}
	}
	glyph_slots[slot] = (unsigned short)(overlay.glyph_count + 1);
	glyph_slot_generations[slot] = cache_generation;
	overlay_counts.rasterized++;
	entry = &overlay.glyphs[overlay.glyph_count++];
	entry->font = font;
	entry->pixel_size = pixel_size;
	entry->codepoint = codepoint;
	entry->width = (short)width;
	entry->height = (short)height;
	entry->x_offset = (short)x_offset;
	entry->y_offset = (short)y_offset;
	entry->advance = posix_ui_font_advance(font, (float)pixel_size, codepoint, 0);
	entry->atlas_x = (short)overlay.shelf_x;
	entry->atlas_y = (short)overlay.shelf_y;
	if (bitmap && width > 0 && height > 0)
	{
		int row;

		for (row = 0; row < height; row++)
			memcpy(overlay.atlas_pixels + (size_t)(overlay.shelf_y + row) * ATLAS_SIZE + overlay.shelf_x,
				bitmap + (size_t)row * width, (size_t)width);
		if (overlay.atlas_dirty_top > overlay.shelf_y)
			overlay.atlas_dirty_top = overlay.shelf_y;
		if (overlay.atlas_dirty_bottom < overlay.shelf_y + height)
			overlay.atlas_dirty_bottom = overlay.shelf_y + height;
		overlay.shelf_x += width + 2;
		if (height > overlay.shelf_height)
			overlay.shelf_height = height;
	}
	if (bitmap)
		posix_ui_font_free(bitmap);
	return entry;
}

static void forget_glyphs(void)
{
	/* (every cached answer with them: a new generation) */
	if (!++cache_generation)
		cache_generation = 1;
	overlay.glyph_count = 0;
	overlay.shelf_x = overlay.shelf_y = 2;
	overlay.shelf_height = 0;
}

/* a text's glyphs as quads, in window pixels (scale: window pixels a layout
pixel) */
static void lay_out_text(int index, float scale, float origin_x, float origin_y, int *atlas_full)
{
	const char *text = overlay.text + overlay.texts[index].offset;
	const char *cursor = text;
	int font = overlay.texts[index].font;
	int pixel_size = (int)floorf(overlay.texts[index].size * scale + 0.5f);
	float ascent, descent, pen_x, pen_y, width;
	unsigned int codepoint, previous = 0;

	if (pixel_size < 4 || !posix_ui_font_metrics(font, (float)pixel_size, &ascent, &descent))
		return;
	int previous_font = -1;

	width = measure(font, (float)pixel_size, text);
	pen_x = origin_x + overlay.texts[index].x * scale;
	if (overlay.texts[index].align == UI_ALIGN_CENTER)
		pen_x -= width * 0.5f;
	else if (overlay.texts[index].align == UI_ALIGN_RIGHT)
		pen_x -= width;
	/* (y the line's top: the baseline an ascent below, centred in the size) */
	pen_y = origin_y + overlay.texts[index].y * scale + ((float)pixel_size - (ascent + descent)) * 0.5f + ascent;
	pen_x = floorf(pen_x + 0.5f);
	pen_y = floorf(pen_y + 0.5f);
	while ((codepoint = next_codepoint(&cursor)) != 0)
	{
		struct glyph *entry;
		struct quad *quad;
		int face = glyph_font(font, codepoint);

		if (previous && face == previous_font)
			pen_x += advance(face, (float)pixel_size, codepoint, previous) -
				advance(face, (float)pixel_size, codepoint, 0);
		entry = glyph(face, pixel_size, codepoint, atlas_full);
		if (!entry)
			return;
		if (entry->width > 0 && (quad = new_quad()) != NULL)
		{
			/* (in window pixels: the caller knows) */
			quad->x = pen_x + entry->x_offset;
			quad->y = pen_y + entry->y_offset;
			quad->width = entry->width;
			quad->height = entry->height;
			quad->top = quad->bottom = overlay.texts[index].color;
			quad->u0 = (float)entry->atlas_x / ATLAS_SIZE;
			quad->v0 = (float)entry->atlas_y / ATLAS_SIZE;
			quad->u1 = (float)(entry->atlas_x + entry->width) / ATLAS_SIZE;
			quad->v1 = (float)(entry->atlas_y + entry->height) / ATLAS_SIZE;
			quad->radius = -1.0f; /* (marks it as in window pixels) */
			quad->thickness = overlay.texts[index].skew;
			quad->layer = overlay.texts[index].layer;
		}
		pen_x += entry->advance;
		previous = codepoint;
		previous_font = face;
	}
}

static void put_vertex(struct vertex *vertex, float x, float y, float u, float v, float local_x, float local_y,
	float half_width, float half_height, float radius, float thickness, unsigned int color)
{
	vertex->x = x;
	vertex->y = y;
	vertex->u = u;
	vertex->v = v;
	vertex->local_x = local_x;
	vertex->local_y = local_y;
	vertex->half_width = half_width;
	vertex->half_height = half_height;
	vertex->radius = radius;
	vertex->thickness = thickness;
	vertex->color[0] = (unsigned char)(color >> 24);
	vertex->color[1] = (unsigned char)(color >> 16);
	vertex->color[2] = (unsigned char)(color >> 8);
	vertex->color[3] = (unsigned char)color;
}

void ui_overlay_present(int x, int y, int width, int height, int window_width, int window_height)
{
	float scale, origin_x, origin_y;
	int shape_count, index, count = 0, atlas_full = 0;
	double start = now_ms();

	/* (a frame's cutouts go with it, drawn or not: a minimized window's
	would fill the four and leave old ones cut out once it is shown) */
	overlay.layer = 0;
	if (!overlay.quad_count && !overlay.text_count)
	{
		overlay.cutout_count = 0;
		return;
	}
	if (!set_up() || width <= 0 || height <= 0)
	{
		overlay.quad_count = overlay.text_count = overlay.text_used = 0;
		overlay.cutout_count = 0;
		return;
	}
	/* (the layout's 480 lines fill the picture's height; a wider picture
	has margins either side of its 640 columns, which a screen may reach
	with x below 0 or past 640) */
	scale = (float)height / LAYOUT_HEIGHT;
	if (scale != overlay.last_scale)
	{
		/* (other sizes: the glyphs packed again) */
		forget_glyphs();
		overlay.last_scale = scale;
	}
	/* the picture's top left, in window pixels from the window's top */
	origin_x = (float)x + ((float)width - LAYOUT_WIDTH * scale) * 0.5f;
	origin_y = (float)(window_height - (y + height));

	/* the text's glyphs */
	shape_count = overlay.quad_count;
	for (index = 0; index < overlay.text_count; index++)
		lay_out_text(index, scale, origin_x, origin_y, &atlas_full);

	/* each layer's shapes, then its text, then the next layer's */
	{
	int layer, pass;

	for (layer = 0; layer < MAXIMUM_LAYERS; layer++)
	for (pass = 0; pass < 2; pass++)
	for (index = pass ? shape_count : 0; index < (pass ? overlay.quad_count : shape_count) &&
		count + 6 <= MAXIMUM_QUADS * 6; index++)
	{
		const struct quad *quad = &overlay.quads[index];
		struct vertex *v = &overlay.vertices[count];
		float left, top, right, bottom, half_width, half_height, radius, thickness, grow;
		unsigned int top_color = quad->top, bottom_color = quad->bottom;

		if (quad->layer != layer)
			continue;
		if (index < shape_count && (quad->radius == ICON_MARK || quad->radius == PICTURE_MARK))
		{
			/* an icon: layout to window pixels, its layer in shape.x (the
			picture: the same, marked as the picture's) */
			float layer_index = quad->thickness;
			float mark = quad->radius;

			left = origin_x + quad->x * scale;
			top = origin_y + quad->y * scale;
			right = left + quad->width * scale;
			bottom = top + quad->height * scale;
			put_vertex(&v[0], left, top, quad->u0, quad->v0, layer_index, 0, 0, 0, mark, 0, top_color);
			put_vertex(&v[1], right, top, quad->u1, quad->v0, layer_index, 0, 0, 0, mark, 0, top_color);
			put_vertex(&v[2], left, bottom, quad->u0, quad->v1, layer_index, 0, 0, 0, mark, 0, top_color);
			put_vertex(&v[3], right, top, quad->u1, quad->v0, layer_index, 0, 0, 0, mark, 0, top_color);
			put_vertex(&v[4], right, bottom, quad->u1, quad->v1, layer_index, 0, 0, 0, mark, 0, top_color);
			put_vertex(&v[5], left, bottom, quad->u0, quad->v1, layer_index, 0, 0, 0, mark, 0, top_color);
		}
		else if (index < shape_count)
		{
			/* a shape: layout to window pixels, a pixel larger all round for
			the smooth edge */
			left = origin_x + quad->x * scale;
			top = origin_y + quad->y * scale;
			right = left + quad->width * scale;
			bottom = top + quad->height * scale;
			half_width = (right - left) * 0.5f;
			half_height = (bottom - top) * 0.5f;
			radius = quad->radius * scale;
			thickness = quad->thickness > 0.0f ? fmaxf(1.0f, quad->thickness * scale) : 0.0f;
			grow = 1.0f;
			put_vertex(&v[0], left - grow, top - grow, -1.0f, 0.0f, -half_width - grow, -half_height - grow, half_width, half_height, radius, thickness, top_color);
			put_vertex(&v[1], right + grow, top - grow, -1.0f, 0.0f, half_width + grow, -half_height - grow, half_width, half_height, radius, thickness, top_color);
			put_vertex(&v[2], left - grow, bottom + grow, -1.0f, 0.0f, -half_width - grow, half_height + grow, half_width, half_height, radius, thickness, bottom_color);
			put_vertex(&v[3], right + grow, top - grow, -1.0f, 0.0f, half_width + grow, -half_height - grow, half_width, half_height, radius, thickness, top_color);
			put_vertex(&v[4], right + grow, bottom + grow, -1.0f, 0.0f, half_width + grow, half_height + grow, half_width, half_height, radius, thickness, bottom_color);
			put_vertex(&v[5], left - grow, bottom + grow, -1.0f, 0.0f, -half_width - grow, half_height + grow, half_width, half_height, radius, thickness, bottom_color);
		}
		else
		{
			/* a glyph, already in window pixels (its top leaning right by
			its skew) */
			float lean = quad->thickness * quad->height;

			left = quad->x;
			top = quad->y;
			right = left + quad->width;
			bottom = top + quad->height;
			put_vertex(&v[0], left + lean, top, quad->u0, quad->v0, 0, 0, 0, 0, 0, 0, top_color);
			put_vertex(&v[1], right + lean, top, quad->u1, quad->v0, 0, 0, 0, 0, 0, 0, top_color);
			put_vertex(&v[2], left, bottom, quad->u0, quad->v1, 0, 0, 0, 0, 0, 0, top_color);
			put_vertex(&v[3], right + lean, top, quad->u1, quad->v0, 0, 0, 0, 0, 0, 0, top_color);
			put_vertex(&v[4], right, bottom, quad->u1, quad->v1, 0, 0, 0, 0, 0, 0, top_color);
			put_vertex(&v[5], left, bottom, quad->u0, quad->v1, 0, 0, 0, 0, 0, 0, top_color);
		}
		count += 6;
	}
	}

	/* the renderer's part: the images' new texels, then the vertices drawn
	over the back buffer with the overlay's shaders (once the host has
	compiled them) */
	images_flush();
	{
		struct dk_overlay_draw draw;
		int cutout;

		memset(&draw, 0, sizeof(draw));
		draw.vertex_shader = shader_handle(DK_SHADER_STAGE_VERTEX, vertex_source, &overlay.vertex_shader);
		draw.pixel_shader = shader_handle(DK_SHADER_STAGE_PIXEL, fragment_source, &overlay.pixel_shader);
		draw.vertices = overlay.vertices;
		draw.count = (unsigned long)count;
		draw.stride = sizeof(struct vertex);
		draw.textures[0] = overlay.atlas_id;
		draw.textures[1] = overlay.icons_id;
		draw.textures[2] = overlay.picture_id;
		draw.window_width = window_width;
		draw.window_height = window_height;
		for (cutout = 0; cutout < overlay.cutout_count; cutout++)
		{
			draw.cutouts[cutout][0] = origin_x + overlay.cutouts[cutout][0] * scale;
			draw.cutouts[cutout][1] = origin_y + overlay.cutouts[cutout][1] * scale;
			draw.cutouts[cutout][2] = origin_x + overlay.cutouts[cutout][2] * scale;
			draw.cutouts[cutout][3] = origin_y + overlay.cutouts[cutout][3] * scale;
		}
		if (draw.vertex_shader && draw.pixel_shader && count)
			dk_overlay_draw(&draw);
	}
	overlay.quad_count = overlay.text_count = overlay.text_used = 0;
	overlay.cutout_count = 0;
	overlay.layer = 0;
	overlay.quad_count = overlay.text_count = overlay.text_used = 0;
	overlay.cutout_count = 0;
	overlay.layer = 0;
	if (atlas_full)
	{
		forget_glyphs();
		overlay_counts.atlas_restarts++;
	}
	overlay_counts.present_ms += now_ms() - start;
	/* (said every 300 frames the overlay drew in, when the atlas filled or
	its text took more than 2 ms a frame) */
	if (++overlay_counts.frames >= 300)
	{
		double per_frame = (overlay_counts.measure_ms + overlay_counts.present_ms) / overlay_counts.frames;

		if (overlay_counts.atlas_restarts || per_frame > 2.0)
			platform_log("overlay: %.1f ms a frame on its text (%.1f measuring, %.1f at Present), %u glyphs "
				"rasterized, the atlas full %u times in %u frames", per_frame,
				overlay_counts.measure_ms / overlay_counts.frames, overlay_counts.present_ms / overlay_counts.frames,
				overlay_counts.rasterized, overlay_counts.atlas_restarts, overlay_counts.frames);
		memset(&overlay_counts, 0, sizeof(overlay_counts));
	}
}

#endif
