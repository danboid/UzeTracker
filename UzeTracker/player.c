/*
 *  UzeTracker - sequencer
 *
 *  Runs once per frame from the main loop (right after WaitVsync) and drives
 *  the stock kernel sound engine through TriggerNote() and the per-track
 *  volume/expression/tremolo fields - i.e. only through operations that the
 *  kernel's MIDI song player can also perform. That is what makes the song
 *  export exact: the exporter runs this same code and records every kernel
 *  operation as a MIDI-engine event (note on/off, program change, CC7, CC11,
 *  CC92, CC100).
 *
 *  Patch command streams live in SPI RAM. With the kernel option
 *  PATCH_STREAM_CALLBACK=1 the kernel asks us for a stream when a note is
 *  triggered; we copy it into a small per-channel RAM buffer.
 *
 *  Supported effects (ProTracker numbering where it makes sense):
 *    7xy tremolo (rate x, depth y)       8xx track volume 00-7F (CC7)
 *    Axy volume slide (expression)       Bxx position jump
 *    Cxx volume 00-40 (note velocity, or expression if no note)
 *    Dxx pattern break (decimal row)     Fxx speed 01-1F / tempo 20-FF, F00 stop
 *    E9x retrigger  EAx/EBx fine vol up/down  ECx note cut  EDx note delay
 *  Note "OFF" sends a note-off (release) like a MIDI note-off.
 */
#include "tracker.h"
#include <string.h>

extern Track tracks[CHANNELS];

#define CHBUF 64
static char chbuf[NUM_CH][3+CHBUF];

u8 play_mode, play_pos, play_row, play_pat, play_tick, play_speed, play_tempo;
u8 ch_mute;
chstate_t chs[NUM_CH];
volatile u8 play_rowchanged;
bool exporting;

static u16 tempo_acc;
static bool do_jump, do_break, do_stop, pos_pending;
static u8 jump_pos, break_row;

/* export hooks implemented in export.c */
bool export_pos_enter(u8 pos);
void export_end(void);

/*---------------------------------------------------------------------------
 * Kernel callback: return the RAM copy of a patch command stream
 *-------------------------------------------------------------------------*/
const char* PatchStreamCallback(u8 channel,u8 patch){
	if(patch>=MAX_INST || channel>=NUM_CH) return NULL;
	u32 a=inst_addr(patch);
	u8 len=sr_rd(a+INST_LEN);
	if(len<2) return NULL;
	char* b=&chbuf[channel][3];
	if(len>CHBUF){
		u8 n=(CHBUF-2)/3;
		sr_read(a+INST_STREAM,b,n*3);
		b[n*3]=0;
		b[n*3+1]=(char)PATCH_END;
	}else{
		sr_read(a+INST_STREAM,b,len);
		b[len-1]=(char)PATCH_END;
	}
	return b;
}

void player_init(void){
	for(u8 i=0;i<NUM_CH;i++){
		chbuf[i][0]=chbuf[i][1]=chbuf[i][2]=(char)PATCH_END;  /* guards for PC_LOOP_END scan */
		chs[i].inst=0; chs[i].vel=127; chs[i].expr=127; chs[i].vol=127; chs[i].prog=0xff;
	}
	play_mode=PLAY_STOP;
}

/*---------------------------------------------------------------------------
 * Kernel level operations (all sound goes through these two)
 *-------------------------------------------------------------------------*/
void play_note(u8 ch,u8 inst,u8 note,u8 vel){
	chstate_t* s=&chs[ch];
	if(vel) s->expr=127;            /* kernel resets expression on trigger */
	if(ch==NOISE_CH){
		note=inst;                  /* kernel: on the noise channel the note selects the patch */
	}else if(vel && s->prog!=inst){
		s->prog=inst;
		if(exporting) export_prog(ch,inst);
	}
	if(exporting){ export_note(ch,note,vel); return; }
	if(ch_mute&(1<<ch)) return;
	TriggerNote(ch,inst,note,vel<<1);
}

void play_ctrl(u8 ch,u8 ctrl,u8 val){
	if(exporting){ export_ctrl(ch,ctrl,val); return; }
	Track* t=&tracks[ch];
	u8 v=val<<1;
	switch(ctrl){
		case 7:   t->trackVol=v; break;
		case 11:  t->expressionVol=v; break;
		case 92:  t->tremoloLevel=v; break;
		case 100: t->tremoloRate=v; break;
	}
}

void player_stop_sound(void){
	for(u8 i=0;i<NUM_CH;i++){
		tracks[i].noteVol=0;
		tracks[i].envelopeStep=0;
		tracks[i].trackVol=255;
	}
}

/*---------------------------------------------------------------------------
 * Sequencer
 *-------------------------------------------------------------------------*/
static void reset_channels(void){
	for(u8 i=0;i<NUM_CH;i++){
		chstate_t* s=&chs[i];
		s->vel=127; s->expr=127; s->vol=127;
		s->cmd=s->param=0; s->cutTick=0xff; s->delayTick=0; s->retrig=0;
		s->note=0;
		if(exporting) s->prog=0xff;
	}
}

void player_start(u8 mode,u8 pos,u8 row){
	reset_channels();
	play_mode=mode;
	play_speed=song_speed;
	play_tempo=song_tempo;
	play_pos=pos;
	play_pat= mode==PLAY_SONG ? order_get(pos) : cur_pat;
	play_row=row;
	play_tick=0;
	tempo_acc = play_tempo<150 ? 150-play_tempo : 0;   /* first tick on the next frame */
	do_jump=do_break=do_stop=false;
	if(!exporting){
		for(u8 i=0;i<NUM_CH;i++) tracks[i].trackVol=255;
	}else{
		for(u8 i=0;i<NUM_CH;i++) play_ctrl(i,7,127);
		pos_pending=true;   /* loop bookkeeping happens on the first tick */
	}
	play_rowchanged=1;
}

void player_stop(void){
	play_mode=PLAY_STOP;
	if(!exporting) player_stop_sound();
}

static void trigger(u8 ch,u8 note,u8 vel){
	chstate_t* s=&chs[ch];
	if(note==NOTE_OFF){
		play_note(ch,s->inst,s->note,0);
	}else{
		s->note=note;
		play_note(ch,s->inst,note,vel);
		if(s->cmd==7){
			play_ctrl(ch,100,(s->param>>4)<<3);
			play_ctrl(ch,92,(s->param&15)<<3);
		}
	}
}

static void set_expr(u8 ch,s16 e){
	if(e<0) e=0;
	if(e>127) e=127;
	if(chs[ch].expr!=e){
		chs[ch].expr=e;
		play_ctrl(ch,11,e);
	}
}

static void do_row(u8 pat,u8 row){
	u8 buf[ROW_SIZE];
	sr_read(pat_addr(pat,row,0),buf,ROW_SIZE);

	for(u8 ch=0;ch<NUM_CH;ch++){
		chstate_t* s=&chs[ch];
		u8 note=buf[ch*4], inst=buf[ch*4+1], cmd=buf[ch*4+2]&15, prm=buf[ch*4+3];
		u8 x=prm>>4, y=prm&15;
		bool hasvol=false;
		u8 vel=s->vel;

		s->cmd=cmd; s->param=prm;
		s->cutTick=0xff; s->delayTick=0; s->retrig=0;

		if(inst){ s->inst=inst-1; s->vel=vel=127; }
		if(cmd==0xC){
			vel = prm>0x40 ? 127 : (prm<<1);
			if(vel>127) vel=127;
			hasvol=true;
		}
		if(note){
			if(cmd==0xE && x==0xD && y){
				s->delayTick=y; s->dnote=note;
				if(hasvol) s->vel=vel;
			}else{
				if(hasvol) s->vel=vel;
				trigger(ch,note,vel);
			}
		}else if(hasvol){
			s->vel=vel;
			set_expr(ch,vel);
		}else if(cmd==7 && prm){
			play_ctrl(ch,100,x<<3);
			play_ctrl(ch,92,y<<3);
		}

		switch(cmd){
			case 0x8:
				s->vol = prm>0x7f?0x7f:prm;
				play_ctrl(ch,7,s->vol);
				break;
			case 0xB:
				jump_pos=prm; do_jump=true;
				break;
			case 0xD:
				break_row=x*10+y; if(break_row>63) break_row=0;
				do_break=true;
				break;
			case 0xF:
				if(prm==0) do_stop=true;
				else if(prm<0x20) play_speed=prm;
				else play_tempo=prm;
				break;
			case 0xE:
				switch(x){
					case 0x9: s->retrig=y; break;
					case 0xA: set_expr(ch,(s16)s->expr+(y<<1)); break;
					case 0xB: set_expr(ch,(s16)s->expr-(y<<1)); break;
					case 0xC:
						if(y==0) set_expr(ch,0);
						else s->cutTick=y;
						break;
				}
				break;
		}
	}
}

static void do_tick_effects(void){
	for(u8 ch=0;ch<NUM_CH;ch++){
		chstate_t* s=&chs[ch];
		if(s->cmd==0xA){
			u8 x=s->param>>4, y=s->param&15;
			if(x) set_expr(ch,(s16)s->expr+(x<<1));
			else if(y) set_expr(ch,(s16)s->expr-(y<<1));
		}
		if(play_tick==s->cutTick) set_expr(ch,0);
		if(s->delayTick && play_tick==s->delayTick){
			trigger(ch,s->dnote,s->vel);
			s->delayTick=0;
		}
		if(s->retrig && (play_tick%s->retrig)==0 && s->note && s->note!=NOTE_OFF){
			trigger(ch,s->note,s->vel);
		}
	}
}

static void advance(void){
	if(do_stop){
		if(exporting) export_end();
		player_stop();
		return;
	}
	bool newpos=false;
	if(do_jump || do_break){
		if(play_mode==PLAY_SONG){
			play_pos = do_jump ? jump_pos : play_pos+1;
			newpos=true;
		}
		play_row = do_break ? break_row : 0;
		do_jump=do_break=false;
	}else{
		play_row++;
		if(play_row>=PAT_ROWS){
			play_row=0;
			if(play_mode==PLAY_SONG){ play_pos++; newpos=true; }
		}
	}
	if(newpos){
		if(play_pos>=song_len) play_pos=song_restart;
		play_pat=order_get(play_pos);
		pos_pending=exporting;   /* checked on the new row's first tick */
	}
	play_rowchanged=1;
}

static void player_tick(void){
	if(play_tick==0){
		if(pos_pending){
			pos_pending=false;
			if(export_pos_enter(play_pos)) return;   /* loop closed: export done */
		}
		do_row(play_pat,play_row);
	}
	else do_tick_effects();
	play_tick++;
	if(play_tick>=play_speed){
		play_tick=0;
		advance();
	}
}

void player_frame(void){
	if(play_mode==PLAY_STOP) return;
	tempo_acc+=play_tempo;
	u8 n=0;
	while(tempo_acc>=150 && n<3 && play_mode!=PLAY_STOP){
		tempo_acc-=150;
		player_tick();
		n++;
	}
}

/* Play a single row (stopped mode, like PT's step) */
void player_play_row(u8 pat,u8 row){
	do_row(pat,row);
	do_jump=do_break=do_stop=false;
}
