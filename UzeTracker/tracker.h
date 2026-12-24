/*
 *  UzeTracker - a native ProTracker style music tracker for the Uzebox
 *  Common definitions
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 */
#ifndef TRACKER_H
#define TRACKER_H

#include <stdbool.h>
#include <stdint.h>
#include <avr/io.h>
#include <avr/pgmspace.h>
#include <uzebox.h>
#include <spiram.h>

#define VERSION_STR "1.2.8"

/*---------------------------------------------------------------------------
 * Song geometry
 *-------------------------------------------------------------------------*/
#define NUM_CH        4      /* 3 wave + 1 noise (inline mixer, 4 channels) */
#define NOISE_CH      3
#define PAT_ROWS      64
/* patterns: 80 with 128 KB of SPI RAM, up to 255 with more (UzeTang: 8 MB), see mem_layout() */
extern u8 max_pat;
#define MAX_PATTERNS  max_pat
#define MAX_ORDERS    255
#define MAX_INST      64
#define CELL_SIZE     4
#define ROW_SIZE      (NUM_CH*CELL_SIZE)        /* 16 */
#define PAT_SIZE      (PAT_ROWS*ROW_SIZE)       /* 1024 */

/* cell bytes: note, inst+1 (0=none), cmd (0-F), param */
#define NOTE_NONE     0
#define NOTE_OFF      0x80

/*---------------------------------------------------------------------------
 * SPI RAM map (linear 17 bit addresses)
 *-------------------------------------------------------------------------*/
#define A_HDR         0x00000UL   /* 256 bytes header           */
#define A_ORDERS      0x00100UL   /* 255 orders                 */
#define A_INST        0x00200UL   /* 64 x 128 instruments       */
#define INST_SIZE     128
#define INST_TYPE     0           /* 0=wave 1=noise 2=pcm(not playable) */
#define INST_LEN      1           /* stream length in bytes (incl. PATCH_END) */
#define INST_NAME     2           /* 22 chars */
#define INST_NAMELEN  22
#define INST_STREAM   32          /* command stream */
#define INST_MAXSTREAM 95         /* max stream bytes stored */
#define A_UNDO        0x02200UL   /* 1024 pattern undo + pat no */
#define A_UNDO_PATNO  0x02600UL
#define A_CLIP_TRACK  0x02800UL   /* 64 x 4 */
#define A_CLIP_CMD    0x02900UL   /* 64 x 2 */
#define A_CLIP_BLOCK  0x02A00UL   /* up to 64 x 4 x 4 */
#define A_CLIP_PAT    0x02E00UL   /* 1024 */
#define A_DIRLIST     0x03A00UL   /* disk op: 96 x 16 */
#define A_PAT         0x04000UL   /* patterns 0-79 x 1K          */
#define A_LOOPINFO    0x18000UL   /* export: 255 x 16            */
#define A_SCRATCH     0x19000UL   /* 28K: export stream / parse area */
#define SCRATCH_SIZE  0x7000UL
#define A_PAT_HI      0x20000UL   /* patterns 80-254, if the SPI RAM is bigger than 128 KB */
#define PAT_LO        80
u32 pat_base(u8 p);
void mem_layout(u8 banks);

/* header offsets */
#define H_MAGIC       0   /* "UZT1" */
#define H_NAME        4   /* 20 chars */
#define H_LEN         24
#define H_RESTART     25
#define H_SPEED       26
#define H_TEMPO       27
#define H_NUMPAT      28
#define SONG_NAMELEN  20

/*---------------------------------------------------------------------------
 * Video / UI
 *-------------------------------------------------------------------------*/
#define SCR_W         80
#define SCR_H         25
#define PAT_Y0        8      /* first pattern row on screen */
#define PAT_VIS       15     /* visible pattern rows */
#define PAT_CY        (PAT_Y0+7)  /* centre (cursor) row */
#define INV           0x80

/* charset extra glyphs (character codes) */
#define CH_BULLET     0x7f
#define CH_TL         0x81
#define CH_TR         0x82
#define CH_BL         0x83
#define CH_BR         0x84
#define CH_H          0x85
#define CH_V          0x86
#define CH_LT         0x87
#define CH_RT         0x88
#define CH_BT         0x89
#define CH_TT         0x8a
#define CH_X          0x8b

extern unsigned char vram[];

void ui_init(void);
void ui_putc(u8 x,u8 y,u8 c,u8 inv);
u8   ui_puts(u8 x,u8 y,const char* s,u8 inv);
u8   ui_puts_P(u8 x,u8 y,const char* s,u8 inv);
void ui_putsn(u8 x,u8 y,const char* s,u8 n,u8 inv);   /* fixed width, space padded */
extern const char hexd[];
void ui_inst_name(u8 x,u8 y,u8 i);
void inst_set_len(u32 a,u8 n);
void ui_hex2(u8 x,u8 y,u8 v,u8 inv);
void ui_dec(u8 x,u8 y,u16 v,u8 digits,u8 inv);
void ui_sdec(u8 x,u8 y,s8 v,u8 inv);                  /* 4 chars, right aligned */
void ui_fill(u8 x,u8 y,u8 w,u8 c,u8 inv);
void ui_invert(u8 x,u8 y,u8 w);
void ui_clear_rows(u8 y,u8 n);
void ui_status_P(const char* s);
void ui_status(const char* s);
void ui_hide_rows(bool hide);
void ui_cursor_band(bool on);  /* hides rows 16..22 (used as lent disk buffer) */
#define LEND_BUF (&vram[16*SCR_W])

/*---------------------------------------------------------------------------
 * SPI RAM helpers
 *-------------------------------------------------------------------------*/
u8   sr_rd(u32 a);
void sr_wr(u32 a,u8 v);
void sr_read(u32 a,void* d,u16 n);
void sr_write(u32 a,const void* s,u16 n);
void sr_fill(u32 a,u8 v,u16 n);
void sr_copy(u32 dst,u32 src,u16 n);
extern bool song_dirty;            /* the song has changes that are not saved */

/*---------------------------------------------------------------------------
 * Song
 *-------------------------------------------------------------------------*/
typedef struct { u8 note,inst,cmd,param; } cell_t;

extern u8 song_len, song_restart, song_speed, song_tempo;
extern char song_name[SONG_NAMELEN+1];

u32 pat_addr(u8 p,u8 row,u8 ch);
u32 inst_addr(u8 i);
u8  order_get(u8 pos);
void order_set(u8 pos,u8 p);

void song_new(void);
void song_clear_patterns(void);
void song_clear_instruments(void);
void song_store_header(void);
void song_load_header(void);
void cell_get(u8 p,u8 row,u8 ch,cell_t* c);
void cell_put(u8 p,u8 row,u8 ch,const cell_t* c);
void inst_default(u8 i);
u8   inst_used_count(void);
u8   pat_used_count(void);

/*---------------------------------------------------------------------------
 * Player (sequencer driving the kernel sound engine)
 *-------------------------------------------------------------------------*/
#define PLAY_STOP     0
#define PLAY_SONG     1
#define PLAY_PATTERN  2

typedef struct {
	u8 note;       /* last triggered note */
	u8 inst;       /* current instrument */
	u8 vel;        /* velocity 0-127 */
	u8 expr;       /* expression 0-127 */
	u8 cmd,param;  /* current effect */
	u8 cutTick;    /* ECx */
	u8 delayTick;  /* EDx */
	u8 dnote,dinst;/* delayed note */
	u8 retrig;     /* E9x */
	u8 prog;       /* program as known by kernel (export) */
	u8 vol;        /* track volume 0-127 (8xx) */
} chstate_t;

extern u8 play_mode;
extern u8 play_pos, play_row, play_pat, play_tick, play_speed, play_tempo;
extern u8 ch_mute;          /* bit per channel */
extern chstate_t chs[NUM_CH];
extern volatile u8 play_rowchanged;

void player_init(void);
void player_start(u8 mode,u8 pos,u8 row);
void player_stop(void);
void player_frame(void);
void player_stop_sound(void);
void play_note(u8 ch,u8 inst,u8 note,u8 vel);   /* live preview / trigger */
void play_ctrl(u8 ch,u8 ctrl,u8 val);
void player_play_row(u8 pat,u8 row);             /* play a single row */

/* export hooks */
extern bool exporting;
void export_note(u8 ch,u8 note,u8 vel);
void export_prog(u8 ch,u8 prog);
void export_ctrl(u8 ch,u8 ctrl,u8 val);

/*---------------------------------------------------------------------------
 * Keyboard (PS/2 via Uzebus keyboard interface on controller port 2)
 *-------------------------------------------------------------------------*/
#define KM_LSHIFT 0x01
#define KM_RSHIFT 0x02
#define KM_LCTRL  0x04
#define KM_RCTRL  0x08
#define KM_LALT   0x10
#define KM_RALT   0x20
#define KM_LWIN   0x40
#define KM_RWIN   0x80
#define KM_SHIFT  (KM_LSHIFT|KM_RSHIFT)
#define KM_CTRL   (KM_LCTRL)
#define KM_ALT    (KM_LALT)

#define KEV_UP    0x80   /* flag in event.flags */
#define KEV_REPEAT 0x40

typedef struct { u8 key; u8 flags; u8 mods; } kev_t;

/* key ids: set 2 scancode, extended keys = 0x80 | scancode, F7 (0x83) -> 0x02 */
#define K_ESC    0x76
#define K_F1     0x05
#define K_F2     0x06
#define K_F3     0x04
#define K_F4     0x0c
#define K_F5     0x03
#define K_F6     0x0b
#define K_F7     0x02
#define K_F8     0x0a
#define K_F9     0x01
#define K_F10    0x09
#define K_F11    0x78
#define K_F12    0x07
#define K_BKSP   0x66
#define K_TAB    0x0d
#define K_ENTER  0x5a
#define K_SPACE  0x29
#define K_LSHIFT 0x12
#define K_RSHIFT 0x59
#define K_LCTRL  0x14
#define K_LALT   0x11
#define K_CAPS   0x58
#define K_BQUOTE 0x0e
#define K_MINUS  0x4e
#define K_EQUAL  0x55
#define K_BSLASH 0x5d
#define K_QUOTE  0x52
#define K_1 0x16
#define K_2 0x1e
#define K_3 0x26
#define K_4 0x25
#define K_5 0x2e
#define K_6 0x36
#define K_7 0x3d
#define K_8 0x3e
#define K_9 0x46
#define K_0 0x45
#define K_A 0x1c
#define K_B 0x32
#define K_C 0x21
#define K_D 0x23
#define K_E 0x24
#define K_F 0x2b
#define K_G 0x34
#define K_H 0x33
#define K_I 0x43
#define K_J 0x3b
#define K_K 0x42
#define K_L 0x4b
#define K_M 0x3a
#define K_N 0x31
#define K_O 0x44
#define K_P 0x4d
#define K_Q 0x15
#define K_R 0x2d
#define K_S 0x1b
#define K_T 0x2c
#define K_U 0x3c
#define K_V 0x2a
#define K_W 0x1d
#define K_X 0x22
#define K_Y 0x35
#define K_Z 0x1a
#define K_COMMA  0x41
#define K_PERIOD 0x49
#define K_SEMI   0x4c
#define K_SLASH  0x4a
#define K_LBRACK 0x54
#define K_RBRACK 0x5b
#define K_KP0    0x70
#define K_KP1    0x69
#define K_KP2    0x72
#define K_KP3    0x7a
#define K_KP4    0x6b
#define K_KP5    0x73
#define K_KP6    0x74
#define K_KP7    0x6c
#define K_KP8    0x75
#define K_KP9    0x7d
#define K_KPDOT  0x71
#define K_KPPLUS 0x79
#define K_KPMINUS 0x7b
#define K_KPMUL  0x7c
#define K_NUMLOCK 0x77
#define K_KPDIV  (0x80|0x4a)
#define K_KPENTER (0x80|0x5a)
#define K_RCTRL  (0x80|0x14)
#define K_RALT   (0x80|0x11)
#define K_LWIN   (0x80|0x1f)
#define K_RWIN   (0x80|0x27)
#define K_MENU   (0x80|0x2f)
#define K_UP     (0x80|0x75)
#define K_DOWN   (0x80|0x72)
#define K_LEFT   (0x80|0x6b)
#define K_RIGHT  (0x80|0x74)
#define K_HOME   (0x80|0x6c)
#define K_END    (0x80|0x69)
#define K_PGUP   (0x80|0x7d)
#define K_PGDN   (0x80|0x7a)
#define K_INS    (0x80|0x70)
#define K_DEL    (0x80|0x71)

void kbd_vsync(void);              /* call from VSYNC callback */
bool kbd_get(kev_t* ev);
void kbd_push_key(u8 key);
extern volatile u8 kbd_mods;
extern volatile bool kbd_seen;
char kbd_ascii(u8 key,u8 mods);    /* printable char or 0 */
s8   kbd_hex(u8 key);              /* 0-15 or -1 */

/*---------------------------------------------------------------------------
 * Mouse (SNES mouse on controller port 1)
 *-------------------------------------------------------------------------*/
extern u8 mouse_x, mouse_y;        /* character cell */
extern bool mouse_present;
#define MB_LEFT  1
#define MB_RIGHT 2
#define MB_START 4      /* joypad START: sent as ESC */
#define MB_SELECT 8     /* joypad SELECT: play / stop song   (joy_pressed) */
#define MB_L     16     /* joypad L / R: pattern number -/+ (joy_pressed, auto-repeat) */
#define MB_R     32
extern u8 joy_pressed;
void editor_joy(u8 b);
u8 mouse_update(void);
void mouse_init(void);             /* returns newly pressed buttons */
extern u8 mouse_buttons;

/*---------------------------------------------------------------------------
 * MIDI IN (UART, 31250 baud)
 *-------------------------------------------------------------------------*/
void midi_init(void);
void midi_poll(void);
extern u8 midi_activity;

/*---------------------------------------------------------------------------
 * Editor
 *-------------------------------------------------------------------------*/
#define SCREEN_PATTERN 0
#define SCREEN_PATCH   1
#define SCREEN_DISK    2
#define SCREEN_POSED   3
#define SCREEN_HELP    4

extern u8 screen;
extern u8 cur_inst, cur_pos, cur_pat, cur_row, cur_ch, cur_field;
extern u8 edit_mode, rec_mode;
extern u8 octave, edit_step;
extern bool multikey, keyoff_rec;
extern u8 redraw;   /* dirty flags */
#define RD_PANEL   1
#define RD_PATTERN 2
#define RD_INSTLIST 4
#define RD_SCREEN  8
#define RD_ALL     0x0f

void editor_init(void);
void editor_key(const kev_t* ev);
void editor_mouse(u8 pressed);
void editor_draw(void);
void note_on(u8 note,u8 vel,u8 src);      /* src 0=keyboard 1=midi */
void note_off(u8 note,u8 src);
void select_inst(u8 i);
void draw_panel(void);
void draw_pattern(void);
void draw_instlist(void);
void draw_frame(void);
u8   text_input(u8 x,u8 y,char* buf,u8 maxlen,bool upper);  /* modal; returns 1 if confirmed */
bool ask_yes_no_P(const char* q);

/* patch editor */
void patched_draw(void);
void patched_key(const kev_t* ev);
void patched_mouse(u8 x,u8 y,u8 btn);
extern u8 pe_line, pe_field;
void rename_inst(void);
void rename_song(void);
void toggle_type(void);

/* disk op */
void diskop_enter(void);
void diskop_draw(void);
void diskop_key(const kev_t* ev);
void diskop_mouse(u8 x,u8 y,u8 btn);
bool disk_mount(void);
void diskop_autoload(void);
extern bool sd_ok;

/* position editor */

void set_screen(u8 s);
u8   piano_note(u8 key);
void editor_follow(void);
void editor_after_stop(void);

/* notes */
void note_name(u8 note,char* out);   /* 3 chars */

/* patch command names */
extern const char pc_names[][17] PROGMEM;
bool pc_signed(u8 cmd);
#define NUM_PC 15

#endif
