/*
 *  UzeTracker - song export to the kernel's MIDI music engine format
 *
 *  The sequencer is run frame by frame with sound output replaced by event
 *  logging. The result is the same compact stream midiconv produces
 *  (delta-time + MIDI events, 60 ticks/second, 'S'/'E' loop markers), so a game
 *  plays it with the stock kernel:  InitMusicPlayer(patches); StartSong(song);
 *
 *  The stream is built in SPI RAM (A_SCRATCH). When playback returns to an
 *  order position already visited, an 'E' marker is written and an 'S' marker
 *  is spliced in where that position was first entered.
 */
#include "tracker.h"
#include <string.h>

static u16 ex_len;         /* bytes in stream */
static u16 ex_delta;       /* frames since last event */
static u8  ex_status;      /* running status */
static bool ex_done, ex_overflow, ex_looped;
static u16 loop_x, loop_a; /* splice point and delta before it */

#define LI_FLAG  0
#define LI_X     1   /* u16 */
#define LI_A     3   /* u16 */
#define LI_PROG  5   /* 4 */
#define LI_VOL   9   /* 4 */

static void put(u8 b){
	if(ex_len>=SCRATCH_SIZE-16){ ex_overflow=true; ex_done=true; return; }
	sr_wr(A_SCRATCH+ex_len,b);
	ex_len++;
}

/* MIDI variable-length number into out[], returns its length */
static u8 varlen(u8* out,u16 v){
	u8 t[3], m=0, k=0;
	t[m++]=v&0x7f;
	while(v>>=7) t[m++]=(v&0x7f)|0x80;
	while(m) out[k++]=t[--m];
	return k;
}

static void put_varlen(u16 v){
	u8 b[3], n=varlen(b,v);
	for(u8 i=0;i<n;i++) put(b[i]);
}

static void ev_begin(u8 status){
	put_varlen(ex_delta);
	ex_delta=0;
	if(status!=ex_status) put(status);
	ex_status=status;
}

void export_note(u8 ch,u8 note,u8 vel){
	if(ex_done) return;
	ev_begin(0x90|ch); put(note&0x7f); put(vel&0x7f);
}
void export_prog(u8 ch,u8 prog){
	if(ex_done) return;
	ev_begin(0xc0|ch); put(prog&0x7f);
}
void export_ctrl(u8 ch,u8 ctrl,u8 val){
	if(ex_done) return;
	ev_begin(0xb0|ch); put(ctrl); put(val&0x7f);
}

static void put_meta(u8 type){
	put_varlen(ex_delta); ex_delta=0;
	put(0xff); put(type);
}

static void put_marker(char c){
	put_meta(0x06); put(0x01); put(c);
}

void export_end(void){
	if(ex_done) return;
	put_meta(0x2f);
	ex_done=true;
}

/* returns true when the song loops back (export finished) */
bool export_pos_enter(u8 pos){
	u32 li=A_LOOPINFO+((u16)pos<<4);
	if(ex_done) return true;
	if(sr_rd(li+LI_FLAG)){
		/* loop: restore program/volume state of the loop start, then 'E' */
		for(u8 ch=0;ch<NUM_CH;ch++){
			u8 p=sr_rd(li+LI_PROG+ch), v=sr_rd(li+LI_VOL+ch);
			if(ch!=NOISE_CH && p!=0xff && chs[ch].prog!=p) export_prog(ch,p);
			if(chs[ch].vol!=v) export_ctrl(ch,7,v);
		}
		put_marker('E');
		loop_x=SpiRamReadU16((u8)(li>>16),(u16)(li+LI_X));
		loop_a=SpiRamReadU16((u8)(li>>16),(u16)(li+LI_A));
		ex_looped=true;
		ex_done=true;
		play_mode=PLAY_STOP;
		return true;
	}
	sr_wr(li+LI_FLAG,1);
	SpiRamWriteU16((u8)(li>>16),(u16)(li+LI_X),ex_len);
	SpiRamWriteU16((u8)(li>>16),(u16)(li+LI_A),ex_delta);
	for(u8 ch=0;ch<NUM_CH;ch++){
		sr_wr(li+LI_PROG+ch,chs[ch].prog);
		sr_wr(li+LI_VOL+ch,chs[ch].vol);
	}
	ex_status=0;   /* first event of a position always carries its status byte */
	return false;
}

/*
 * Render the song into SPI RAM. Returns the final stream length (after the
 * 'S' splice), or 0 on overflow. The final stream is at A_SCRATCH.
 */
u16 export_render(void){
	sr_fill(A_LOOPINFO,0,MAX_ORDERS*16);
	ex_len=0; ex_delta=0; ex_status=0;
	ex_done=ex_overflow=ex_looped=false;

	/* the first event (CC7 at frame 0) writes the initial 0 delta that StartSong skips */
	exporting=true;
	player_start(PLAY_SONG,0,0);
	u32 frames=0;
	while(play_mode!=PLAY_STOP && !ex_done){
		player_frame();
		ex_delta++;
		if(ex_delta>=0x3fff){ /* keep varlen in 2 bytes: emit a dummy marker */
			put_marker('-');
		}
		frames++;
		if(frames>60UL*60*30){ export_end(); break; }   /* 30 minutes: give up looking for a loop */
		if((frames&0x3ff)==0) WaitVsync(1);              /* keep the display/audio alive */
	}
	if(!ex_done) export_end();
	exporting=false;
	play_mode=PLAY_STOP;
	for(u8 i=0;i<NUM_CH;i++) chs[i].prog=0xff;
	if(ex_overflow) return 0;

	if(ex_looped){
		/* splice: at loop_x the stream holds varlen(d); replace with
		   varlen(a) FF 06 01 'S' varlen(d-a) */
		u16 d=0, x=loop_x; u8 b, n=0;
		do{ b=sr_rd(A_SCRATCH+x+n); d=(d<<7)|(b&0x7f); n++; }while(b&0x80);
		u8 ins[16]; u8 k=0;
		k=varlen(ins,loop_a);
		ins[k++]=0xff; ins[k++]=0x06; ins[k++]=0x01; ins[k++]='S';
		k+=varlen(&ins[k],d-loop_a);
		/* shift tail right by k-n bytes (from the end) */
		s8 shift=k-n;
		if(ex_len+shift>=SCRATCH_SIZE) return 0;
		for(u16 i=ex_len;i>x+n;i--){
			sr_wr(A_SCRATCH+i-1+shift, sr_rd(A_SCRATCH+i-1));
		}
		for(u8 i=0;i<k;i++) sr_wr(A_SCRATCH+x+i,ins[i]);
		ex_len+=shift;
	}
	return ex_len;
}
