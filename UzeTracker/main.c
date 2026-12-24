/*
 *  UzeTracker - a native ProTracker 2.3 style music tracker for the Uzebox
 *
 *  Hardware: SPI RAM (128K) and SD card required; PS/2 keyboard through the
 *  Uzebox keyboard interface on controller port 2; optional SNES mouse on
 *  port 1; optional MIDI IN on the UART.
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 */
#include "tracker.h"
#include <string.h>

static void vsync_cb(void){
	kbd_vsync();
}

static void fatal_P(const char* msg){
	ui_clear_rows(0,SCR_H);
	ui_puts_P(2,10,msg,0);
	while(1) WaitVsync(1);
}

int main(void){
	ui_init();
	InitMusicPlayer(NULL);            /* kernel default master volume, as in games */
	disk_mount();                     /* also initialises the SPI RAM */
	u8 banks=SpiRamInitGetSize();
	if(banks<2)
		fatal_P(PSTR("NO 128K SPI RAM"));
	mem_layout(banks);
	midi_init();
	player_init();
	song_new();
	song_clear_instruments();
	SetUserPreVsyncCallback(&vsync_cb);
	WaitVsync(8);                     /* let a SNES mouse settle */
	editor_init();
	if(!sd_ok) ui_status_P(PSTR("NO SD CARD"));
	else{ ui_status_P(PSTR("UzeTracker " VERSION_STR)); diskop_autoload(); }
	song_dirty=false;

	kev_t ev;
	u8 pmode=PLAY_STOP;
	for(;;){
		WaitVsync(1);
		player_frame();               /* sequencer first: steady timing */
		midi_poll();
		for(u8 n=0;n<4 && kbd_get(&ev);n++) editor_key(&ev);
		u8 pressed=mouse_update();
		if(pressed) editor_mouse(pressed);
		if(joy_pressed) editor_joy(joy_pressed);
		editor_follow();
		if(play_mode!=pmode){ pmode=play_mode; editor_after_stop(); redraw|=RD_PANEL; }
		editor_draw();
	}
}
