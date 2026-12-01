/*
 *  UzeTracker - patch (instrument) editor
 *
 *  Edits a Uzebox sound engine patch: a list of <delta frames, command, param>
 *  entries terminated by PATCH_END, exactly as in a patches .inc file.
 *  SPACE toggles edit mode. With edit mode off the music keyboard (and MIDI)
 *  previews the patch; edits are audible on the next note.
 */
#include "tracker.h"
#include <string.h>

u8 pe_line, pe_field;
static u8 pe_top;

/* ENV_SPEED and SLIDE take signed parameters, the rest 0-255 */
bool pc_signed(u8 cmd){ return cmd==PC_ENV_SPEED || cmd==PC_SLIDE; }

const char pc_names[][17] PROGMEM = {
	"PC_ENV_SPEED","PC_NOISE_PARAMS","PC_WAVE","PC_NOTE_UP","PC_NOTE_DOWN",
	"PC_NOTE_CUT","PC_NOTE_HOLD","PC_ENV_VOL","PC_PITCH","PC_TREMOLO_LEVEL",
	"PC_TREMOLO_RATE","PC_SLIDE","PC_SLIDE_SPEED","PC_LOOP_START","PC_LOOP_END",
};



#define PE_LINES 15
#define PE_MAXCMD ((INST_MAXSTREAM-2)/3)
#define PE_PLAYMAX 20   /* commands that fit the playback buffer */

static u8 n_cmds(void){
	u8 len=sr_rd(inst_addr(cur_inst)+INST_LEN);
	return len>=2 ? (len-2)/3 : 0;
}

static void set_len(u8 n){
	u32 a=inst_addr(cur_inst);
	sr_wr(a+INST_LEN,n*3+2);
	sr_wr(a+INST_STREAM+n*3,0);
	sr_wr(a+INST_STREAM+n*3+1,PATCH_END);
}

static void cmd_get(u8 k,u8* c){ sr_read(inst_addr(cur_inst)+INST_STREAM+k*3,c,3); }
static void cmd_put(u8 k,const u8* c){ sr_write(inst_addr(cur_inst)+INST_STREAM+k*3,c,3); }

static void cmd_insert(u8 k,const u8* c){
	u8 n=n_cmds(), t[3];
	if(n>=PE_MAXCMD){ ui_status_P(PSTR("PATCH FULL")); return; }
	for(s8 i=n-1;i>=(s8)k;i--){ cmd_get(i,t); cmd_put(i+1,t); }
	cmd_put(k,c);
	set_len(n+1);
}

static void cmd_delete(u8 k){
	u8 n=n_cmds(), t[3];
	if(k>=n) return;
	for(u8 i=k;i<n-1;i++){ cmd_get(i+1,t); cmd_put(i,t); }
	set_len(n-1);
}

void patched_draw(void){
	char name[INST_NAMELEN+1];
	u32 a=inst_addr(cur_inst);
	sr_read(a+INST_NAME,name,INST_NAMELEN); name[INST_NAMELEN]=0;
	u8 type=sr_rd(a+INST_TYPE);
	u8 n=n_cmds();

	ui_clear_rows(7,1);
	ui_puts_P(1,7,PSTR("PATCH"),0);
	ui_hex2(7,7,cur_inst,0);
	ui_putsn(10,7,name,INST_NAMELEN,0);
	ui_puts_P(33,7,type==0?PSTR("WAVE "):type==1?PSTR("NOISE"):PSTR("PCM  "),INV);
	ui_puts_P(40,7,edit_mode?PSTR(" EDIT "):PSTR(" PLAY "),edit_mode?INV:0);
	ui_puts_P(47,7,PSTR("TAB:type ALT+N:name INS/DEL =/-"),0);

	if(pe_line<pe_top) pe_top=pe_line;
	if(pe_line>=pe_top+PE_LINES) pe_top=pe_line-PE_LINES+1;

	for(u8 r=0;r<PE_LINES;r++){
		u8 y=PAT_Y0+r, k=pe_top+r;
		ui_clear_rows(y,1);
		if(k>n) continue;
		ui_dec(2,y,k,2,0);
		if(k==n){
			ui_puts_P(6,y,PSTR("WAIT"),0); ui_dec(11,y,0,3,0);
			ui_puts_P(16,y,PSTR("PATCH_END"),0);
			ui_puts_P(36,y,PSTR("(INS here to append)"),0);
		}else{
			u8 c[3]; cmd_get(k,c);
			ui_puts_P(6,y,PSTR("WAIT"),0); ui_dec(11,y,c[0],3,0);
			if(c[1]<NUM_PC){
				ui_puts_P(16,y,pc_names[c[1]]+3,0);
			}else{ ui_puts_P(16,y,PSTR("CMD"),0); ui_dec(20,y,c[1],3,0); }
			if(pc_signed(c[1])) ui_sdec(30,y,(s8)c[2],0); else ui_dec(31,y,c[2],3,0);
			if(k>=PE_PLAYMAX) ui_putc(65,y,'!',0);
		}
		if(k==pe_line){
			static const u8 fx[3][2] PROGMEM={{11,3},{16,13},{30,4}};
			if(k<n || pe_field!=1) ui_invert(pgm_read_byte(&fx[pe_field][0]),y,pgm_read_byte(&fx[pe_field][1]));
			else ui_invert(16,y,9);
			ui_putc(1,y,'>',0);
		}
	}
	if(n>PE_PLAYMAX) ui_status_P(PSTR("! = NOT PLAYED (MAX 20)"));
}

void rename_inst(void){
	char name[INST_NAMELEN+1];
	u32 a=inst_addr(cur_inst);
	sr_read(a+INST_NAME,name,INST_NAMELEN); name[INST_NAMELEN]=0;
	ui_status_P(PSTR("PATCH NAME:"));
	if(text_input(13,24,name,INST_NAMELEN,false)){
		char nb[INST_NAMELEN]; memset(nb,0,sizeof(nb)); strncpy(nb,name,INST_NAMELEN);
		sr_write(a+INST_NAME,nb,INST_NAMELEN);
	}
	redraw|=RD_SCREEN|RD_PANEL;
}

void toggle_type(void){
	u32 a=inst_addr(cur_inst);
	u8 t=sr_rd(a+INST_TYPE);
	sr_wr(a+INST_TYPE,t==0?1:0);
	redraw|=RD_SCREEN|RD_PANEL;
}

static void adjust(s16 d){
	u8 n=n_cmds();
	if(pe_line>=n) return;
	u8 c[3]; cmd_get(pe_line,c);
	if(pe_field==0){ s16 v=(s16)c[0]+d; if(v<0)v=0; if(v>255)v=255; c[0]=v; }
	else if(pe_field==1){ s16 v=(s16)c[1]+(d>0?1:-1); if(v<0)v=NUM_PC-1; if(v>=NUM_PC)v=0; c[1]=v; }
	else{
		bool sg=pc_signed(c[1]);
		s16 v=(sg?(s16)(s8)c[2]:c[2])+d;
		s16 lo=sg?-128:0, hi=sg?127:255;
		c[2]=(u8)(v<lo?lo:v>hi?hi:v);
	}
	cmd_put(pe_line,c);
	redraw|=RD_SCREEN;
}

void patched_key(const kev_t* ev){
	u8 key=ev->key, m=ev->mods;
	bool sh=m&KM_LSHIFT, al=m&KM_LALT, ct=m&KM_LCTRL;
	u8 n=n_cmds();

	if(al && key==K_N){ rename_inst(); return; }
	if(key==K_TAB){ toggle_type(); return; }
	switch(key){
		case K_UP:   if(pe_line) pe_line--; redraw|=RD_SCREEN; return;
		case K_DOWN: if(pe_line<n) pe_line++; redraw|=RD_SCREEN; return;
		case K_PGUP: pe_line = pe_line>PE_LINES?pe_line-PE_LINES:0; redraw|=RD_SCREEN; return;
		case K_PGDN: pe_line = pe_line+PE_LINES<n?pe_line+PE_LINES:n; redraw|=RD_SCREEN; return;
		case K_LEFT: if(pe_field) pe_field--; redraw|=RD_SCREEN; return;
		case K_RIGHT:if(pe_field<2) pe_field++; redraw|=RD_SCREEN; return;
		case K_ENTER: note_on(60,127,0); note_off(60,0); return;
		case K_INS: {
			u8 c[3]={0,PC_ENV_SPEED,0};
			if(pe_line<n) cmd_get(pe_line,c);
			cmd_insert(pe_line,c);
			redraw|=RD_SCREEN|RD_PANEL; return;
		}
		case K_DEL:
			cmd_delete(pe_line);
			if(pe_line>n_cmds()) pe_line=n_cmds();
			redraw|=RD_SCREEN|RD_PANEL; return;
	}
	if(edit_mode){
		if(key==K_EQUAL||key==K_KPPLUS){ adjust(sh?10:1); return; }
		if(key==K_MINUS||key==K_KPMINUS){ adjust(sh?-10:-1); return; }
		if(key==K_N && pe_field==2 && pe_line<n){
			u8 c[3]; cmd_get(pe_line,c); c[2]=(u8)(-(s8)c[2]); cmd_put(pe_line,c); redraw|=RD_SCREEN; return;
		}
		return;
	}
	if(sh||al||ct) return;
	u8 note=piano_note(key);
	if(note && note!=NOTE_OFF && !(ev->flags&KEV_REPEAT)) note_on(note,127,0);
}

void patched_mouse(u8 x,u8 y,u8 btn){
	if(y==7){
		if(x>=10 && x<32) rename_inst();
		else if(x>=33 && x<38) toggle_type();
		else if(x>=40 && x<46){ edit_mode=!edit_mode; redraw|=RD_SCREEN|RD_PANEL; }
		return;
	}
	u8 k=pe_top+(y-PAT_Y0);
	if(k>n_cmds()) return;
	u8 f = x<15?0 : x<29?1 : 2;
	if(k==pe_line && f==pe_field){
		adjust(btn&MB_RIGHT ? -1 : 1);
	}else{
		pe_line=k; pe_field=f;
	}
	redraw|=RD_SCREEN;
}

/* header row 7 is handled by the editor (mute toggles) except in this screen */
