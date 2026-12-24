/*
 *  UzeTracker - text UI primitives for video mode 80 (UzeboxPC variant,
 *  128 glyphs + inverse video in the upper half of the tileset).
 */
#include "tracker.h"
#include <string.h>

/* Colours are BBGGGRRR */
#define C_BLACK  0x00
#define C_WHITE  0xFF
#define C_BLUE   0x80
#define C_DBLUE  0x40
#define C_GRAY   0x52
#define C_LGRAY  0xA4
#define C_YELLOW 0x3F
#define C_GREEN  0x38
#define C_CYAN   0xF8

/* display list: one entry per colour band (scanline = row*8) */
#define DL_N 8
static m80_dlist_tdef dlist[DL_N];

static const u8 dl_init[DL_N][3] PROGMEM = {
	/* first row, bg, fg */
	{0,  C_BLUE,  C_WHITE},   /* title */
	{1,  C_GRAY,  C_WHITE},   /* panel */
	{6,  C_BLACK, C_YELLOW},  /* separator + channel header */
	{PAT_Y0, C_BLACK, C_LGRAY},
	{PAT_CY, C_DBLUE, C_WHITE},
	{PAT_CY+1, C_BLACK, C_LGRAY},
	{23, C_BLACK, C_GRAY},
	{24, C_GRAY,  C_WHITE},
};

void ui_init(void){
	for(u8 i=0;i<DL_N;i++){
		u8 r=pgm_read_byte(&dl_init[i][0]);
		dlist[i].vramrow=r;
		dlist[i].tilerow=0;
		dlist[i].bgc=pgm_read_byte(&dl_init[i][1]);
		dlist[i].fgc=pgm_read_byte(&dl_init[i][2]);
		dlist[i].next=(i==DL_N-1)?0xff:pgm_read_byte(&dl_init[i+1][0])*8;
	}
	m80_dlist=dlist;
	mouse_init();
	for(u16 i=0;i<SCR_W*SCR_H;i++) vram[i]=0;
}

/* Hide rows 16..22 (fg=bg) while they are lent to UzeFS as a sector buffer */
void ui_hide_rows(bool hide){
	dlist[5].fgc = hide ? C_BLACK : C_LGRAY;
}

void ui_cursor_band(bool on){
	dlist[4].bgc = on ? C_DBLUE : C_BLACK;
}

void ui_putc(u8 x,u8 y,u8 c,u8 inv){
	if(x>=SCR_W) return;
	if(c<32) c=' ';
	vram[y*SCR_W+x]=(u8)(c-32)|inv;
}

u8 ui_puts(u8 x,u8 y,const char* s,u8 inv){
	char c;
	while((c=*s++)!=0 && x<SCR_W) ui_putc(x++,y,c,inv);
	return x;
}

u8 ui_puts_P(u8 x,u8 y,const char* s,u8 inv){
	char c;
	while((c=pgm_read_byte(s++))!=0 && x<SCR_W) ui_putc(x++,y,c,inv);
	return x;
}

void ui_inst_name(u8 x,u8 y,u8 i){
	char nm[INST_NAMELEN];
	sr_read(inst_addr(i)+INST_NAME,nm,INST_NAMELEN);
	ui_putsn(x,y,nm,INST_NAMELEN,0);
}

void ui_putsn(u8 x,u8 y,const char* s,u8 n,u8 inv){
	while(n--){
		char c=*s;
		if(c) s++; else c=' ';
		ui_putc(x++,y,c,inv);
	}
}

const char hexd[] PROGMEM = "0123456789ABCDEF";

void ui_hex2(u8 x,u8 y,u8 v,u8 inv){
	ui_putc(x,y,pgm_read_byte(&hexd[v>>4]),inv);
	ui_putc(x+1,y,pgm_read_byte(&hexd[v&15]),inv);
}

void ui_dec(u8 x,u8 y,u16 v,u8 digits,u8 inv){
	x+=digits;
	while(digits--){
		ui_putc(--x,y,'0'+(v%10),inv);
		v/=10;
	}
}

void ui_sdec(u8 x,u8 y,s8 v,u8 inv){
	char b[5]; u8 n=0; u16 a = v<0 ? -(s16)v : v;
	b[4]=0;
	for(s8 i=3;i>=0;i--){
		if(a || i==3){ b[i]='0'+a%10; a/=10; n=i; }
		else b[i]=' ';
	}
	if(v<0) b[n-1]='-';
	ui_puts(x,y,b,inv);
}

void ui_fill(u8 x,u8 y,u8 w,u8 c,u8 inv){
	while(w--) ui_putc(x++,y,c,inv);
}

void ui_invert(u8 x,u8 y,u8 w){
	u8* p=&vram[y*SCR_W+x];
	while(w--) *p++^=0x80;
}

void ui_clear_rows(u8 y,u8 n){
	memset(&vram[y*SCR_W],0,n*SCR_W);
}

void ui_status_P(const char* s){
	ui_clear_rows(24,1);
	ui_puts_P(1,24,s,0);
}

void ui_status(const char* s){
	ui_clear_rows(24,1);
	ui_puts(1,24,s,0);
}

/*---------------------------------------------------------------------------
 * SPI RAM helpers
 *-------------------------------------------------------------------------*/
u8   sr_rd(u32 a){ return SpiRamReadU8((u8)(a>>16),(u16)a); }

void sr_read(u32 a,void* d,u16 n){ SpiRamReadInto((u8)(a>>16),(u16)a,d,n); }

/* Every change to the song's positions, patches and patterns goes through here, so
   this is the one place that notices unsaved changes. The header (page 0), the undo,
   clipboard and file list area and the export/parser area are not part of the song. */
bool song_dirty;
void sr_write(u32 a,const void* s,u16 n){
	u16 p=a>>8;
	if(p && (p<(A_UNDO>>8) || p>=(A_PAT>>8)) && (p<(A_LOOPINFO>>8) || p>=(A_PAT_HI>>8))) song_dirty=true;
	SpiRamWriteFrom((u8)(a>>16),(u16)a,(void*)s,n);
}
void sr_wr(u32 a,u8 v){ sr_write(a,&v,1); }
u8 max_pat;

/* patterns 0-79 below 128K, the rest from A_PAT_HI */
__attribute__((noinline)) u32 pat_base(u8 p){ return ((u32)p<<10)+(p<PAT_LO?A_PAT:A_PAT_HI-((u32)PAT_LO<<10)); }

/* how many patterns the SPI RAM holds (banks of 64 KB): 80, or up to 255 */
void mem_layout(u8 banks){
	u32 n=PAT_LO;
	if(banks>2) n+=(((u32)banks<<16)-A_PAT_HI)>>10;
	max_pat=n>255?255:(u8)n;
}

u32 pat_addr(u8 p,u8 row,u8 ch){ return pat_base(p)+((u16)row<<4)+(ch<<2); }
u32 inst_addr(u8 i){ return A_INST+((u16)i<<7); }
u8  order_get(u8 pos){ return sr_rd(A_ORDERS+pos); }
void order_set(u8 pos,u8 p){ sr_wr(A_ORDERS+pos,p); }

void sr_fill(u32 a,u8 v,u16 n){
	u8 buf[32];
	memset(buf,v,sizeof(buf));
	while(n){
		u16 c = n>sizeof(buf)?sizeof(buf):n;
		/* never cross a 64K bank in one transfer */
		u16 room = 0x10000UL-(u16)a;
		if((u16)a!=0 && c>room) c=room;
		sr_write(a,buf,c);
		a+=c; n-=c;
	}
}

void sr_copy(u32 dst,u32 src,u16 n){
	u8 buf[32];
	while(n){
		u16 c = n>sizeof(buf)?sizeof(buf):n;
		sr_read(src,buf,c);
		sr_write(dst,buf,c);
		src+=c; dst+=c; n-=c;
	}
}

/*---------------------------------------------------------------------------
 * Notes
 *-------------------------------------------------------------------------*/
static const char nnames[] PROGMEM = "C-C#D-D#E-F-F#G-G#A-A#B-";

void note_name(u8 note,char* out){
	if(note==NOTE_NONE){ out[0]=out[1]=out[2]='-'; }
	else if(note==NOTE_OFF){ out[0]='O'; out[1]='F'; out[2]='F'; }
	else{
		u8 o=note/12, n=note%12;
		out[0]=pgm_read_byte(&nnames[n*2]);
		out[1]=pgm_read_byte(&nnames[n*2+1]);
		out[2]= o==0 ? '-' : '0'+(o-1);   /* MIDI octave numbering, C-4 = 60 */
	}
}
