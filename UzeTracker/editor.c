/*
 *  UzeTracker - main screen, pattern editor and ProTracker 2.3 key bindings
 */
#include "tracker.h"
#include <string.h>

u8 screen;
u8 cur_inst, cur_pos, cur_pat, cur_row, cur_ch, cur_field;
u8 edit_mode, rec_mode;
u8 octave=3, edit_step=1;
bool multikey, keyoff_rec;
u8 redraw=RD_ALL;

static u8 stored_rows[5]={0,16,32,48,63};
static u8 stored_cmd[10][2];
static bool mark_active;
static u8 mark_row, mark_ch;
static u8 clip_block_len;
static u8 kp_hi;            /* keypad instrument bank (0x00,0x10,0x20,0x30) */
static bool kp_toggle8c;
static u8 mk_next;          /* multikey round robin */

/* held music-keyboard notes (PS/2 keys and MIDI) */
#define HELD_N 8
static u8 held_note[HELD_N], held_ch[HELD_N], held_src[HELD_N];

/*---------------------------------------------------------------------------
 * Helpers
 *-------------------------------------------------------------------------*/
static inline u8 disp_pat(void){ return cur_pat; }

static void sync_pat(void){
	cur_pat=order_get(cur_pos);
}

static void undo_save(void){
	sr_copy(A_UNDO,pat_base(cur_pat),PAT_SIZE);
	sr_wr(A_UNDO_PATNO,cur_pat);
}

/* CTRL+U: put back the pattern as it was before the last edit */
static void undo_swap(void){
	u8 p=sr_rd(A_UNDO_PATNO);
	if(p>=MAX_PATTERNS) return;
	sr_copy(pat_base(p),A_UNDO,PAT_SIZE);
	ui_status_P(PSTR("UNDONE"));
}

static void move_row(s8 d){
	s16 r=(s16)cur_row+d;
	while(r<0) r+=PAT_ROWS;
	while(r>=PAT_ROWS) r-=PAT_ROWS;
	cur_row=r;
	redraw|=RD_PATTERN;
}

void select_inst(u8 i){
	cur_inst=i&(MAX_INST-1);
	redraw|=RD_PANEL|RD_INSTLIST;
	if(screen==SCREEN_PATCH){ pe_line=0; redraw|=RD_SCREEN; }
}

/*---------------------------------------------------------------------------
 * Music keyboard (PS/2 piano keys) - ProTracker layout
 *-------------------------------------------------------------------------*/
static const u8 pianokeys[][2] PROGMEM = {
	/* low row (octave) */
	{K_Z,0},{K_S,1},{K_X,2},{K_D,3},{K_C,4},{K_V,5},{K_G,6},{K_B,7},{K_H,8},{K_N,9},
	{K_J,10},{K_M,11},{K_COMMA,12},{K_L,13},{K_PERIOD,14},{K_SEMI,15},{K_SLASH,16},
	/* high row (octave+1) */
	{K_Q,12},{K_2,13},{K_W,14},{K_3,15},{K_E,16},{K_R,17},{K_5,18},{K_T,19},{K_6,20},
	{K_Y,21},{K_7,22},{K_U,23},{K_I,24},{K_9,25},{K_O,26},{K_0,27},{K_P,28},{K_LBRACK,29},
	{K_EQUAL,30},{K_RBRACK,31},
};

/* returns MIDI note, NOTE_OFF for the key-off key, or 0 */
u8 piano_note(u8 key){
	if(key==K_1 || key==K_BQUOTE) return NOTE_OFF;
	for(u8 i=0;i<sizeof(pianokeys)/2;i++){
		if(pgm_read_byte(&pianokeys[i][0])==key){
			u16 n=(octave+1)*12+pgm_read_byte(&pianokeys[i][1]);
			return n>127?0:n;
		}
	}
	return 0;
}

static u8 note_channel(void){
	if(!multikey) return cur_ch;
	/* round robin over the wave channels, skipping ones holding a key */
	for(u8 t=0;t<3;t++){
		u8 c=mk_next; mk_next=(mk_next+1)%3;
		bool busy=false;
		for(u8 i=0;i<HELD_N;i++) if(held_note[i] && held_ch[i]==c) busy=true;
		if(!busy) return c;
	}
	return mk_next;
}

static void write_note_cell(u8 pat,u8 row,u8 ch,u8 note,bool withInst){
	cell_t c;
	cell_get(pat,row,ch,&c);
	c.note=note;
	if(withInst && note!=NOTE_OFF) c.inst=cur_inst+1;
	cell_put(pat,row,ch,&c);
	redraw|=RD_PATTERN;
}

void note_on(u8 note,u8 vel,u8 src){
	if(note==0 || note>127) return;
	u8 ch;
	if(screen==SCREEN_PATCH){
		u8 type=sr_rd(inst_addr(cur_inst)+INST_TYPE);
		ch = type==1 ? NOISE_CH : (cur_ch==NOISE_CH?0:cur_ch);
	}else ch=note_channel();

	/* remember for release */
	for(u8 i=0;i<HELD_N;i++){
		if(held_note[i]==0){ held_note[i]=note; held_ch[i]=ch; held_src[i]=src; break; }
	}
	play_note(ch,cur_inst,note,vel);

	if(screen!=SCREEN_PATTERN) return;
	if(rec_mode && play_mode!=PLAY_STOP){
		/* record into the playing pattern, quantised to the nearest row */
		u8 row=play_row;
		if(play_tick>(play_speed>>1)) row=(row+1)&(PAT_ROWS-1);
		write_note_cell(play_pat,row,ch,note,true);
	}else if(edit_mode && play_mode==PLAY_STOP){
		undo_save();
		write_note_cell(cur_pat,cur_row,ch,note,true);
		if(!multikey || ch==2) move_row(edit_step);
	}
}

void note_off(u8 note,u8 src){
	for(u8 i=0;i<HELD_N;i++){
		if(held_note[i]==note && held_src[i]==src){
			u8 ch=held_ch[i];
			held_note[i]=0;
			if(chs[ch].note==note || play_mode==PLAY_STOP)
				play_note(ch,cur_inst,note,0);
			if(keyoff_rec && rec_mode && play_mode!=PLAY_STOP && screen==SCREEN_PATTERN){
				cell_t c; u8 row=play_row;
				if(play_tick>(play_speed>>1)) row=(row+1)&(PAT_ROWS-1);
				cell_get(play_pat,row,ch,&c);
				if(c.note==0){ c.note=NOTE_OFF; cell_put(play_pat,row,ch,&c); redraw|=RD_PATTERN; }
			}
			return;
		}
	}
}

static void key_off_entry(void){
	/* the key-off key in edit mode writes an OFF note */
	if(edit_mode && play_mode==PLAY_STOP && cur_field==0){
		undo_save();
		write_note_cell(cur_pat,cur_row,cur_ch,NOTE_OFF,false);
		move_row(edit_step);
	}else if(rec_mode && play_mode!=PLAY_STOP){
		write_note_cell(play_pat,play_row,cur_ch,NOTE_OFF,false);
	}
}

/*---------------------------------------------------------------------------
 * Drawing
 *-------------------------------------------------------------------------*/
#define PX_VAL 8
static const char lbl_panel[] PROGMEM =
	"POS\0PATT\0LEN\0SPEED\0TEMPO\0";

typedef struct { u8 x,y,w,id; } hot_t;
enum { HS_POS=1,HS_PAT,HS_LEN,HS_SPEED,HS_TEMPO, HS_PLAY,HS_STOP,HS_EDIT,HS_PLAYPAT,HS_REC,HS_DISK,
       HS_PATCHED,HS_POSED,HS_HELP,HS_INST,HS_OCT,HS_STEP,HS_MULTI,HS_KEYOFF,HS_TYPE,HS_NAME, HS_RESTART, HS_SONGNAME };

static const hot_t hots[] PROGMEM = {
	{13,1,2,HS_POS},{13,2,2,HS_PAT},{13,3,2,HS_LEN},{13,4,2,HS_SPEED},{13,5,2,HS_TEMPO},
	{18,1,9,HS_PLAY},{28,1,9,HS_STOP},{38,1,10,HS_EDIT},
	{18,2,9,HS_PLAYPAT},{28,2,9,HS_REC},{38,2,10,HS_DISK},
	{18,3,9,HS_PATCHED},{28,3,9,HS_POSED},{38,3,10,HS_HELP},
	{26,4,2,HS_OCT},{36,4,2,HS_STEP},{38,4,10,HS_RESTART},
	{60,1,2,HS_INST},{65,1,10,HS_TYPE},{52,2,28,HS_NAME},
	{52,4,9,HS_MULTI},{63,4,14,HS_KEYOFF},{66,3,13,HS_SONGNAME},
};

static const char btn_txt[] PROGMEM =
	" PLAY    \0 STOP    \0 EDIT     \0 PATTERN \0 RECORD  \0 DISK OP  \0"
	" PATCH ED\0 POS +/- \0 UNDO     \0";

void draw_frame(void){
	ui_clear_rows(0,SCR_H);
	ui_puts_P(1,0,PSTR("UZETRACKER " VERSION_STR ""),0);
	ui_dec(19,0,max_pat,3,0); ui_puts_P(23,0,PSTR("PATTERNS"),0);
	const char* l=lbl_panel;
	for(u8 i=0;i<5;i++){
		ui_puts_P(1,1+i,l,0);
		ui_puts_P(13,1+i,PSTR("-+"),INV);
		while(pgm_read_byte(l++));
	}
	ui_puts_P(18,4,PSTR("OCTAVE  -+ STEP   -+ REST"),0);
	ui_invert(26,4,2); ui_invert(36,4,2);
	for(u8 y=1;y<=5;y++) ui_putc(50,y,CH_V,0);
	ui_puts_P(52,1,PSTR("PATCH"),0); ui_puts_P(60,1,PSTR("-+"),INV);
	ui_puts_P(18,5,PSTR("MOUSE   KBD   SD   MIDI"),0);
	ui_puts_P(52,3,PSTR("CMDS    SONG"),0);
	ui_puts_P(52,5,PSTR("STATUS"),0);
	ui_puts_P(65,1,PSTR("TYPE"),0);
	ui_fill(0,6,SCR_W,CH_H,0);
	ui_puts_P(1,23,PSTR("SPC:edit RALT:play song RCTRL:play pattern RSHIFT:record ALT+D:disk ALT+S:patch"),0);
	redraw=RD_ALL;
}

static void draw_chheader(void){
	ui_clear_rows(7,1);
	for(u8 c=0;c<NUM_CH;c++){
		u8 x=4+c*12;
		ui_putc(x-1,7,CH_V,0);
		ui_puts_P(x,7,PSTR("CH"),0);
		ui_putc(x+2,7,'1'+c,0);
		ui_puts_P(x+4,7,(ch_mute&(1<<c))?PSTR("MUTED"):c==NOISE_CH?PSTR("NOISE"):PSTR("WAVE"),(ch_mute&(1<<c))?INV:0);
	}
	ui_putc(51,7,CH_V,0);
	ui_puts_P(53,7,PSTR("PATCHES"),0);
}

static void toggle_txt(u8 x,u8 y,const char* s,bool on){
	x=ui_puts_P(x,y,s,INV);
	ui_puts_P(x,y,on?PSTR(" ON "):PSTR(" OFF"),INV);
}

void draw_panel(void){
	u8 v[5]={cur_pos,cur_pat,song_len,play_mode?play_speed:song_speed,play_mode?play_tempo:song_tempo};
	for(u8 i=0;i<5;i++) ui_dec(PX_VAL,1+i,v[i],4,0);
	ui_putc(25,4,'0'+octave,0);
	ui_dec(34,4,edit_step,2,0);
	ui_dec(44,4,song_restart,3,0);

	/* state buttons: highlighted (normal video) when active */
	u16 act = (play_mode==PLAY_SONG) | (edit_mode<<2) | ((play_mode==PLAY_PATTERN)<<3) | (rec_mode<<4)
	        | ((screen==SCREEN_DISK)<<5) | ((screen==SCREEN_PATCH)<<6) ;
	const char* b=btn_txt;
	for(u8 i=0;i<9;i++){
		ui_puts_P(18+(i%3)*10,1+i/3,b,(act>>i)&1?0:INV);
		while(pgm_read_byte(b++));
	}

	/* current patch */
	u8 h[INST_STREAM];
	sr_read(inst_addr(cur_inst),h,INST_STREAM);
	ui_hex2(58,1,cur_inst,0);
	ui_puts_P(70,1,h[INST_TYPE]==0?PSTR("WAVE "):h[INST_TYPE]==1?PSTR("NOISE"):PSTR("PCM! "),INV);
	ui_putsn(52,2,(const char*)&h[INST_NAME],INST_NAMELEN,0);
	ui_dec(57,3,h[INST_LEN]>=2?(h[INST_LEN]-2)/3:0,2,0);
	ui_putsn(66,3,song_name,13,0);
	toggle_txt(52,4,PSTR("MULTI"),multikey);
	toggle_txt(63,4,PSTR("KEYOFF REC"),keyoff_rec);

	ui_putc(24,5,mouse_present?CH_BULLET:'-',0);
	ui_putc(30,5,kbd_seen?CH_BULLET:'-',0);
	ui_putc(35,5,sd_ok?CH_BULLET:'-',0);
	const char* st;
	if(play_mode) st = rec_mode?PSTR("RECORDING "):play_mode==PLAY_SONG?PSTR("PLAY SONG "):PSTR("PLAY PATT ");
	else st = edit_mode?PSTR("EDIT      "):PSTR("STOPPED   ");
	ui_puts_P(59,5,st,0);
}

static void draw_midi_led(void){
	ui_putc(42,5,midi_activity?CH_BULLET:'-',0);
}

void draw_pattern(void){
	u8 buf[ROW_SIZE];
	char nn[3];
	u8 pat=disp_pat();
	u8 b0=0,b1=0;
	if(mark_active){ b0=mark_row<cur_row?mark_row:cur_row; b1=mark_row<cur_row?cur_row:mark_row; }

	for(u8 r=0;r<PAT_VIS;r++){
		u8 y=PAT_Y0+r;
		s16 row=(s16)cur_row+r-(PAT_CY-PAT_Y0);
		u8* v=&vram[y*SCR_W];
		memset(v,0,52);
		if(row<0 || row>=PAT_ROWS) continue;
		sr_read(pat_addr(pat,row,0),buf,ROW_SIZE);
		ui_dec(1,y,row,2,0);
		for(u8 c=0;c<NUM_CH;c++){
			u8 x=4+c*12;
			u8* cl=&buf[c*4];
			bool inblk = mark_active && c==mark_ch && row>=b0 && row<=b1;
			ui_putc(x-1,y,CH_V,inblk?INV:0);
			note_name(cl[0],nn);
			if(cl[0]==0){ ui_puts_P(x,y,PSTR("---"),0); }
			else { ui_putc(x,y,nn[0],0); ui_putc(x+1,y,nn[1],0); ui_putc(x+2,y,nn[2],0); }
			if(cl[1]) ui_hex2(x+4,y,cl[1]-1,0); else ui_puts_P(x+4,y,PSTR(".."),0);
			if(cl[2]==0 && cl[3]==0) ui_puts_P(x+7,y,PSTR("..."),0);
			else { ui_putc(x+7,y,pgm_read_byte(&hexd[cl[2]&15]),0); ui_hex2(x+8,y,cl[3],0); }
		}
		ui_putc(51,y,CH_V,0);
	}
	/* cursor */
	if(screen==SCREEN_PATTERN){
		u8 x=4+cur_ch*12;
		static const u8 fx[6] PROGMEM={0,4,5,7,8,9};
		ui_invert(x+pgm_read_byte(&fx[cur_field]),PAT_CY,cur_field==0?3:1);
	}
}

void draw_instlist(void){
	for(u8 r=0;r<PAT_VIS;r++){
		u8 y=PAT_Y0+r;
		s16 i=(s16)cur_inst+r-(PAT_CY-PAT_Y0);
		ui_fill(52,y,28,' ',0);
		if(i<0 || i>=MAX_INST) continue;
		ui_putc(52,y,i==cur_inst?'>':' ',0);
		ui_hex2(53,y,i,0);
		ui_inst_name(56,y,i);
	}
}

void editor_draw(void){
	if(redraw&RD_SCREEN){
		draw_chheader();
		redraw|=RD_PATTERN|RD_INSTLIST;
	}
	if(redraw&RD_PANEL) draw_panel();
	switch(screen){
		case SCREEN_PATTERN:
			if(redraw&RD_PATTERN) draw_pattern();
			if(redraw&RD_INSTLIST) draw_instlist();
			break;
		case SCREEN_PATCH:
			if(redraw&(RD_PATTERN|RD_SCREEN|RD_INSTLIST)) patched_draw();
			break;
		case SCREEN_DISK:
			if(redraw&RD_SCREEN) diskop_draw();
			break;
	}
	draw_midi_led();
	redraw=0;
}

void set_screen(u8 s){
	if(screen==s) s=SCREEN_PATTERN;
	screen=s;
	ui_clear_rows(7,16);
	ui_cursor_band(s==SCREEN_PATTERN);
	if(s==SCREEN_DISK) diskop_enter();
	redraw=RD_ALL;
}

/*---------------------------------------------------------------------------
 * Modal helpers
 *-------------------------------------------------------------------------*/
static u8 idle_frame(void){
	WaitVsync(1);
	player_frame();
	midi_poll();
	return mouse_update();
}

/* Two clickable buttons on the status line (mouse or joypad pointer).
   choice_hit: 1 = first button, 0 = second, -1 = no hit */
static u8 cb_x, cb_w1, cb_w2;
static void choice_draw(u8 x,const char* a,const char* b){
	u8 e=ui_puts_P(x,24,a,INV);
	cb_x=x; cb_w1=e-x;
	cb_w2=ui_puts_P(e+1,24,b,INV)-(e+1);
}
static s8 choice_hit(u8 pressed){
	if(!(pressed&MB_LEFT) || mouse_y!=24) return -1;
	u8 x=mouse_x, b=cb_x+cb_w1+1;
	if(x>=cb_x && x<cb_x+cb_w1) return 1;
	if(x>=b && x<b+cb_w2) return 0;
	return -1;
}

u8 text_input(u8 x,u8 y,char* buf,u8 maxlen,bool upper){
	u8 len=strlen(buf);
	s8 h;
	kev_t ev;
	choice_draw(x+maxlen+2,PSTR(" OK "),PSTR(" CANCEL "));
	do{
		ui_putsn(x,y,buf,maxlen+1,0);
		ui_putc(x+len,y,len<maxlen?' ':buf[len-1],INV);
		h=choice_hit(idle_frame());
		while(h<0 && kbd_get(&ev)){
			if(ev.flags&KEV_UP) continue;
			if(ev.key==K_ENTER || ev.key==K_KPENTER) h=1;
			else if(ev.key==K_ESC) h=0;
			else if(ev.key==K_BKSP){ if(len) buf[--len]=0; }
			else{
				char c=kbd_ascii(ev.key,ev.mods);
				if(c && len<maxlen){
					if(upper && c>='a' && c<='z') c-=32;
					buf[len++]=c; buf[len]=0;
				}
			}
		}
	}while(h<0);
	ui_status_P(PSTR(""));
	return h;
}

bool ask_yes_no_P(const char* q){
	s8 h;
	kev_t ev;
	ui_clear_rows(24,1);
	choice_draw(ui_puts_P(1,24,q,0)+1,PSTR(" YES "),PSTR(" NO "));
	do{
		h=choice_hit(idle_frame());
		while(h<0 && kbd_get(&ev)){
			if(ev.flags&KEV_UP) continue;
			if(ev.key==K_Y || ev.key==K_ENTER) h=1;
			if(ev.key==K_N || ev.key==K_ESC) h=0;
		}
	}while(h<0);
	ui_status_P(PSTR(""));
	return h;
}

void rename_song(void){
	char nm[SONG_NAMELEN+1];
	strcpy(nm,song_name);
	if(!strcmp_P(nm,PSTR("untitled"))) nm[0]=0;
	ui_status_P(PSTR("SONG NAME:"));
	if(text_input(12,24,nm,SONG_NAMELEN,false) && nm[0]){ strcpy(song_name,nm); song_dirty=true; }
}

/*---------------------------------------------------------------------------
 * Pattern operations (on the current pattern)
 *-------------------------------------------------------------------------*/
static cell_t cc;
static u8 b0,b1,bch;
static void cget(u8 r,u8 ch){ cell_get(cur_pat,r,ch,&cc); }
static void cput(u8 r,u8 ch){ cell_put(cur_pat,r,ch,&cc); }

/* insert (push down) or delete (pull up) a row in a channel */
static void ch_shift(u8 ch,u8 row,bool ins,bool cmdOnly){
	cell_t s;
	for(u8 i=row;i<PAT_ROWS;i++){
		u8 r = ins ? PAT_ROWS-1-(i-row) : i;
		s16 src = ins ? (s16)r-1 : (s16)r+1;
		if(src<row || src>=PAT_ROWS) memset(&s,0,4); else cell_get(cur_pat,src,ch,&s);
		cget(r,ch);
		if(cmdOnly){ cc.cmd=s.cmd; cc.param=s.param; } else cc=s;
		cput(r,ch);
	}
}

static void block_range(void){
	if(mark_active){
		b0=mark_row<cur_row?mark_row:cur_row;
		b1=mark_row<cur_row?cur_row:mark_row;
		bch=mark_ch;
	}else{ b0=b1=cur_row; bch=cur_ch; }
}

static void block_copy(void){
	clip_block_len=b1-b0+1;
	for(u8 r=0;r<clip_block_len;r++){
		cget(b0+r,bch);
		sr_write(A_CLIP_BLOCK+r*4,&cc,4);
	}
}

static void block_clear(void){
	memset(&cc,0,4);
	for(u8 r=b0;r<=b1;r++) cput(r,bch);
}

static void block_paste(bool join){
	cell_t c;
	for(u8 r=0;r<clip_block_len && cur_row+r<PAT_ROWS;r++){
		sr_read(A_CLIP_BLOCK+r*4,&c,4);
		cget(cur_row+r,cur_ch);
		if(!join || c.note){ cc.note=c.note; cc.inst=c.inst; }
		if(!join || c.cmd || c.param){ cc.cmd=c.cmd; cc.param=c.param; }
		cput(cur_row+r,cur_ch);
	}
}

static void transpose_cells(u8 ch,u8 r0,u8 r1,s8 d,bool onlyInst){
	for(u8 r=r0;r<=r1;r++){
		cget(r,ch);
		if(cc.note && cc.note!=NOTE_OFF && (!onlyInst || cc.inst==cur_inst+1)){
			s16 n=(s16)cc.note+d;
			if(n>=12 && n<=127){ cc.note=n; cput(r,ch); }
		}
	}
}

static void track_op(u8 op,u8 which){
	/* op: 0 cut 1 copy 2 paste; which: 0 channel 1 pattern 2 commands */
	u32 pa=pat_base(cur_pat);
	if(which==1){
		if(op==2) sr_copy(pa,A_CLIP_PAT,PAT_SIZE);
		else{
			sr_copy(A_CLIP_PAT,pa,PAT_SIZE);
			if(op==0) sr_fill(pa,0,PAT_SIZE);
		}
	}else{
		u8 sz = which==0?4:2, *p = which==0?&cc.note:&cc.cmd;
		for(u8 r=0;r<PAT_ROWS;r++){
			u32 ca=(which==0?A_CLIP_TRACK:A_CLIP_CMD)+r*sz;
			cget(r,cur_ch);
			if(op==2) sr_read(ca,p,sz);
			else{ sr_write(ca,p,sz); if(op==0) memset(p,0,sz); }
			cput(r,cur_ch);
		}
	}
}

static void play_toggle_stop(void){
	if(play_mode!=PLAY_STOP){ player_stop(); rec_mode=0; }
	else edit_mode=!edit_mode;
}

static void start_play(u8 mode,u8 row,bool rec){
	rec_mode=rec;
	if(rec) edit_mode=1;
	player_start(mode,cur_pos,row);
}

static void hex_entry(s8 h){
	cget(cur_row,cur_ch);
	u8 v=cc.inst?cc.inst-1:0;
	switch(cur_field){
		case 1: v=(h<<4)|(v&15); goto inst;
		case 2: v=(v&0xf0)|h;
		inst:   if(v>=MAX_INST) v=MAX_INST-1; cc.inst=v+1; break;
		case 3: cc.cmd=h; break;
		case 4: cc.param=(h<<4)|(cc.param&15); break;
		case 5: cc.param=(cc.param&0xf0)|h; break;
	}
	cput(cur_row,cur_ch);
	move_row(edit_step);
}

/* ProTracker numeric keypad patch select (see pt2-clone); returns false if not a keypad key */
static const u8 kp_map[][2] PROGMEM = {
	{K_KP0,0},{K_NUMLOCK,1},{K_KPDIV,2},{K_KPMUL,3},{K_KPMINUS,4},
	{K_KP7,5},{K_KP8,6},{K_KP9,7},{K_KP4,9},{K_KP5,10},{K_KP6,11},
	{K_KP1,13},{K_KP2,14},{K_KP3,15},
};
static bool keypad_inst(u8 key){
	if(key==K_KPENTER){ kp_hi=(kp_hi+0x10)&0x30; select_inst(kp_hi|(cur_inst&15)); return true; }
	if(key==K_KPPLUS){ kp_toggle8c=!kp_toggle8c; select_inst(kp_hi|(kp_toggle8c?12:8)); return true; }
	for(u8 i=0;i<sizeof(kp_map)/2;i++)
		if(pgm_read_byte(&kp_map[i][0])==key){ select_inst(kp_hi|pgm_read_byte(&kp_map[i][1])); return true; }
	return false;
}

static s8 digit_key(u8 key){
	char c=kbd_ascii(key,0);
	return (c>='0' && c<='9' && key<0x69) ? c-'0' : -1;   /* top row only, not keypad */
}

static u8 clamp_add(u8 v,s8 d,u8 lo,u8 hi){
	s16 x=(s16)v+d;
	return x<lo?lo:x>hi?hi:x;
}

static void change_value(u8 id,s8 d){
	if((id>=HS_LEN && id<=HS_TEMPO) || id==HS_RESTART) song_dirty=true;
	switch(id){
		case HS_POS: cur_pos=clamp_add(cur_pos,d,0,song_len-1); cur_row=0; break;
		case HS_PAT: order_set(cur_pos,clamp_add(order_get(cur_pos),d,0,MAX_PATTERNS-1)); break;
		case HS_LEN:
			song_len=clamp_add(song_len,d,1,MAX_ORDERS);
			if(cur_pos>=song_len) cur_pos=song_len-1;
			if(song_restart>=song_len) song_restart=0;
			break;
		case HS_SPEED: play_speed=song_speed=clamp_add(song_speed,d,1,31); break;
		case HS_TEMPO: play_tempo=song_tempo=clamp_add(song_tempo,d,32,255); break;
		case HS_OCT: octave=clamp_add(octave,d,0,7); break;
		case HS_STEP: edit_step=clamp_add(edit_step,d,0,16); break;
		case HS_INST: select_inst((cur_inst+d)&(MAX_INST-1)); break;
		case HS_RESTART: song_restart=clamp_add(song_restart,d,0,song_len-1); break;
	}
	sync_pat();
}

static void quick_save(void);

/* insert a copy of the current position after it, or delete the current one */
static void pos_insdel(bool del){
	if(del){
		if(song_len<=1) return;
		for(u8 i=cur_pos;i<song_len-1;i++) order_set(i,order_get(i+1));
		song_len--; song_dirty=true;
		if(cur_pos>=song_len) cur_pos=song_len-1;
		if(song_restart>=song_len) song_restart=0;
	}else{
		if(song_len>=MAX_ORDERS) return;
		for(u8 i=song_len;i>cur_pos;i--) order_set(i,order_get(i-1));
		song_len++;
	}
	sync_pat();
}

/* CTRL + key in the pattern editor */
static void ctrl_op(u8 key){
	block_range();
	switch(key){
		case K_A: ch_mute^=1<<cur_ch; redraw|=RD_SCREEN; return;
		case K_Q: ch_mute=0; redraw|=RD_SCREEN; return;
		case K_B: mark_active=!mark_active; mark_row=cur_row; mark_ch=cur_ch; return;
		case K_C: block_copy(); ui_status_P(PSTR("BLOCK COPIED")); return;
		case K_U: undo_swap(); return;
		case K_INS: case K_DEL: pos_insdel(key==K_DEL); return;
	}
	undo_save();
	switch(key){
		case K_X: block_copy(); block_clear(); mark_active=false; break;
		case K_P: block_paste(false); break;
		case K_J: block_paste(true); break;
		case K_D: for(u8 i=b0;i<=b1;i++) ch_shift(bch,b0,false,false); mark_active=false; break;
		case K_I: for(u8 i=0;i<clip_block_len;i++) ch_shift(cur_ch,cur_row,true,false); block_paste(false); break;
		case K_H: case K_L: transpose_cells(bch,b0,b1,key==K_H?1:-1,false); break;
		case K_K: b0=cur_row; b1=PAT_ROWS-1; bch=cur_ch; block_clear(); break;
	}
}

/*---------------------------------------------------------------------------
 * Key dispatch
 *-------------------------------------------------------------------------*/
static const u8 fkeys[] PROGMEM = {K_F3,K_F4,K_F5,K_F6,K_F7,K_F8,K_F9,K_F10};

void editor_key(const kev_t* ev){
	u8 key=ev->key, m=ev->mods;
	bool rep=ev->flags&KEV_REPEAT;
	bool sh=m&KM_LSHIFT, al=m&KM_LALT, ct=m&KM_LCTRL;
	u8 n;

	redraw|=RD_PANEL|RD_PATTERN;

	/* releases: only the music keyboard cares */
	if(ev->flags&KEV_UP){
		if(key==K_ENTER && screen==SCREEN_PATCH){ note_off(60,0); return; }
		n=piano_note(key);
		if(n && n!=NOTE_OFF) note_off(n,0);
		return;
	}

	/* --- global keys ------------------------------------------------- */
	if(!rep){
		switch(key){
			case K_RALT:   start_play(PLAY_SONG,0,false); return;
			case K_RCTRL:  start_play(PLAY_PATTERN,0,false); return;
			case K_RSHIFT: start_play(PLAY_PATTERN,0,true); return;
		}
	}
	if(key==K_SPACE && screen!=SCREEN_DISK){ if(!rep) play_toggle_stop(); redraw|=RD_SCREEN; return; }
	if(key==K_ESC){
		if(screen!=SCREEN_PATTERN) set_screen(SCREEN_PATTERN);
		mark_active=false;
		return;
	}
	if(!(sh|al|ct) && (key==K_F1 || key==K_F2)){ change_value(HS_OCT,key==K_F1?-1:1); return; }
	if(al && !ct){
		switch(key){
			case K_D: set_screen(SCREEN_DISK); return;
			case K_S: set_screen(SCREEN_PATCH); return;
			case K_N: if(screen==SCREEN_PATCH) break; rename_song(); return;   /* there it names the patch */
			case K_Z: case K_X: case K_C: case K_V:
				ch_mute^=1<<(key==K_Z?0:key==K_X?1:key==K_C?2:3); redraw|=RD_SCREEN; return;
			case K_O: keyoff_rec=!keyoff_rec; return;
			case K_K:
				if(ask_yes_no_P(PSTR("CLEAR PATCH?"))){ inst_default(cur_inst); redraw|=RD_INSTLIST|RD_SCREEN; }
				return;
		}
	}
	if(ct && !al){
		switch(key){
			case K_S: quick_save(); return;
			case K_M: multikey=!multikey; return;
			case K_LEFT: case K_RIGHT: change_value(HS_INST,key==K_LEFT?-1:1); return;
		}
	}
	if(screen!=SCREEN_DISK && !(screen==SCREEN_PATCH && edit_mode) && keypad_inst(key)) return;

	switch(screen){
		case SCREEN_PATCH: patched_key(ev); return;
		case SCREEN_DISK:  diskop_key(ev); return;
	}

	/* --- pattern editor ---------------------------------------------- */
	s8 d=digit_key(key);
	if(d>=0 && (ct||sh||al)){
		if(ct) edit_step=d;
		else{
			cget(cur_row,cur_ch);
			if(sh){ stored_cmd[d][0]=cc.cmd; stored_cmd[d][1]=cc.param; }
			else{ undo_save(); cc.cmd=stored_cmd[d][0]; cc.param=stored_cmd[d][1]; cput(cur_row,cur_ch); move_row(edit_step); }
		}
		return;
	}
	if(al && key==K_BSLASH && cur_row){
		cell_t a; undo_save(); cget(cur_row-1,cur_ch); a=cc;
		cget(cur_row,cur_ch); cc.cmd=a.cmd; cc.param=a.param; cput(cur_row,cur_ch); move_row(1);
		return;
	}
	for(u8 i=0;i<sizeof(fkeys);i++){
		if(pgm_read_byte(&fkeys[i])!=key) continue;
		if(i<3){ if(i!=1) undo_save(); track_op(i, al?1:ct?2:0); return; }
		i-=3;
		if(sh) stored_rows[i]=cur_row;
		else if(al||ct) start_play(PLAY_PATTERN,stored_rows[i],ct);
		else cur_row=stored_rows[i];
		return;
	}
	if(ct){ ctrl_op(key); return; }

	/* navigation */
	bool stopped = play_mode==PLAY_STOP;
	switch(key){
		case K_UP:   if(stopped) move_row(al?-4:sh?-2:-1); return;
		case K_DOWN: if(stopped) move_row(al?4:sh?2:1); return;
		case K_PGUP: if(stopped) move_row(-16); return;
		case K_PGDN: if(stopped) move_row(16); return;
		case K_HOME: cur_row=0; return;
		case K_END:  cur_row=PAT_ROWS-1; return;
		case K_LEFT: case K_RIGHT: {
			s8 dir = key==K_LEFT?-1:1;
			if(al) change_value(HS_PAT,dir);
			else if(sh) change_value(HS_POS,dir);
			else{
				s8 f=(s8)cur_field+dir;
				if(f<0){ f=5; cur_ch=(cur_ch+NUM_CH-1)%NUM_CH; }
				if(f>5){ f=0; cur_ch=(cur_ch+1)%NUM_CH; }
				cur_field=f;
			}
			return;
		}
		case K_TAB:
			cur_ch=(cur_ch+(sh?NUM_CH-1:1))%NUM_CH;
			cur_field=0; return;
		case K_ENTER: case K_BKSP:
			if(!stopped) return;
			if(sh||al){
				if(key==K_BKSP && cur_row==0) return;
				undo_save();
				if(key==K_BKSP) move_row(-1);
				for(u8 c=0;c<NUM_CH;c++) if(al || c==cur_ch) ch_shift(c,cur_row,key==K_ENTER,false);
			}else if(key==K_ENTER){ player_play_row(cur_pat,cur_row); move_row(1); }
			else move_row(-1);
			return;
		case K_DEL:
			if(!edit_mode) return;
			undo_save(); cget(cur_row,cur_ch);
			if(!al && (sh || cur_field<3)){ cc.note=0; cc.inst=0; }
			if(al || sh || cur_field>=3){ cc.cmd=cc.param=0; }
			cput(cur_row,cur_ch);
			move_row(edit_step);
			return;
		case K_INS:
			if(edit_mode && stopped){ undo_save(); ch_shift(cur_ch,cur_row,true,false); }
			return;
	}

	if(sh||al||ct) return;

	/* data entry / music keyboard */
	if(edit_mode && cur_field>0 && stopped){
		s8 h=kbd_hex(key);
		if(h>=0){ undo_save(); hex_entry(h); }
		return;
	}
	n=piano_note(key);
	if(n==NOTE_OFF){ if(!rep) key_off_entry(); return; }
	if(n && !rep) note_on(n,127,0);
}

/*---------------------------------------------------------------------------
 * Mouse
 *-------------------------------------------------------------------------*/
static void hotspot(u8 id,bool first,u8 btn){
	if(id<=HS_TEMPO || id==HS_OCT || id==HS_STEP || id==HS_INST || id==HS_RESTART){
		/* "-+" buttons: first char decrements; right button = x10 */
		s8 dir = (id==HS_RESTART) ? (btn==MB_RIGHT?-1:1) : (first?-1:1);
		change_value(id,(btn==MB_RIGHT && id!=HS_RESTART)?dir*10:dir);
		return;
	}
	switch(id){
		case HS_PLAY:    if(play_mode==PLAY_SONG) player_stop(); else start_play(PLAY_SONG,0,false); break;
		case HS_STOP:    player_stop(); rec_mode=0; break;
		case HS_EDIT:    edit_mode=!edit_mode; break;
		case HS_PLAYPAT: if(play_mode==PLAY_PATTERN) player_stop(); else start_play(PLAY_PATTERN,0,false); break;
		case HS_REC:     if(rec_mode){ player_stop(); rec_mode=0; } else start_play(PLAY_PATTERN,0,true); break;
		case HS_DISK:    set_screen(SCREEN_DISK); break;
		case HS_PATCHED: set_screen(SCREEN_PATCH); break;
		case HS_POSED:   pos_insdel(btn==MB_RIGHT); break;
		case HS_HELP:    undo_swap(); break;
		case HS_MULTI:   multikey=!multikey; break;
		case HS_KEYOFF:  keyoff_rec=!keyoff_rec; break;
		case HS_TYPE:    toggle_type(); break;
		case HS_NAME:    rename_inst(); break;
		case HS_SONGNAME: rename_song(); break;
	}
}

/* joypad SELECT: play / stop the song (like PLAY); L / R: pattern number -/+ (like PATT -+) */
void editor_joy(u8 b){
	if(b&MB_SELECT) hotspot(HS_PLAY,false,MB_LEFT);
	if(b&(MB_L|MB_R)) change_value(HS_PAT,(b&MB_R)?1:-1);
	redraw|=RD_PANEL|RD_SCREEN;
}

void editor_mouse(u8 pressed){
	u8 x=mouse_x, y=mouse_y;
	redraw|=RD_PANEL|RD_PATTERN;
	if(y>=1 && y<=5){
		for(u8 i=0;i<sizeof(hots)/sizeof(hot_t);i++){
			u8 hx=pgm_read_byte(&hots[i].x), hy=pgm_read_byte(&hots[i].y), hw=pgm_read_byte(&hots[i].w);
			if(y==hy && x>=hx && x<hx+hw){ hotspot(pgm_read_byte(&hots[i].id),x==hx,pressed); return; }
		}
		return;
	}
	if(screen==SCREEN_PATCH){ patched_mouse(x,y,pressed); return; }
	if(screen==SCREEN_DISK){ diskop_mouse(x,y,pressed); return; }
	if(y==7){
		if(screen==SCREEN_PATTERN && x>=3 && x<51){ ch_mute^=1<<((x-3)/12); redraw|=RD_SCREEN; }
		return;
	}
	if(y<PAT_Y0 || y>=PAT_Y0+PAT_VIS) return;
	if(screen!=SCREEN_PATTERN) return;
	s8 dy=(s8)y-PAT_CY;
	if(x>=52){
		/* patch list */
		s16 i=(s16)cur_inst+dy;
		if(i>=0 && i<MAX_INST){
			select_inst(i);
			if(pressed&MB_RIGHT) play_note(cur_ch,cur_inst,60,127);
		}
		return;
	}
	if(play_mode!=PLAY_STOP) return;
	s16 row=(s16)cur_row+dy;
	if(row<0 || row>=PAT_ROWS) return;
	cur_row=row;
	if(x>=3 && x<51){
		u8 o=(x-3)%12;
		cur_ch=(x-3)/12;
		cur_field = o<=4?0 : o-4<=2?o-4 : o<=8?3 : o==9?4 : 5;
	}
	if(pressed&MB_RIGHT) player_play_row(cur_pat,cur_row);
}

/*---------------------------------------------------------------------------
 * Quick save (CTRL+S): save song to the last used file name
 *-------------------------------------------------------------------------*/
extern char last_song_file[13];
bool save_song_file(const char* name);
static void quick_save(void){
	if(!last_song_file[0]){ if(screen!=SCREEN_DISK) set_screen(SCREEN_DISK); ui_status_P(PSTR("SAVE WITH S FIRST")); return; }
	save_song_file(last_song_file);
}

void editor_init(void){
	screen=SCREEN_PATTERN;
	cur_inst=cur_pos=cur_row=cur_ch=cur_field=0;
	sync_pat();
	draw_frame();
}

/* called from main loop while playing: follow the song */
void editor_follow(void){
	if(play_mode==PLAY_STOP) return;
	if(play_rowchanged){
		play_rowchanged=0;
		cur_row=play_row;
		if(play_mode==PLAY_SONG){
			if(cur_pos!=play_pos){ cur_pos=play_pos; redraw|=RD_PANEL; }
			cur_pat=play_pat;
		}
		redraw|=RD_PATTERN;
	}
}

void editor_after_stop(void){
	if(play_mode==PLAY_STOP && rec_mode){ rec_mode=0; redraw|=RD_PANEL; }
}
