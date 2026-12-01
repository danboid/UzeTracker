/*
 *  UzeTracker - song data in SPI RAM
 */
#include "tracker.h"
#include <string.h>

u8 song_len, song_restart, song_speed, song_tempo;
char song_name[SONG_NAMELEN+1];

void inst_default(u8 i){
	u8 buf[INST_STREAM];
	u32 a=inst_addr(i);
	memset(buf,0,sizeof(buf));
	buf[INST_TYPE]=0;
	buf[INST_LEN]=2;
	sr_write(a,buf,sizeof(buf));
	inst_set_len(a,0);
}

/* stream of n commands: set the length and write the <0,PATCH_END> tail */
void inst_set_len(u32 a,u8 n){
	static const u8 tail[2] PROGMEM={0,PATCH_END};
	u8 t[2]; memcpy_P(t,tail,2);
	sr_wr(a+INST_LEN,n*3+2);
	sr_write(a+INST_STREAM+n*3,t,2);
}

/* default patches: plain sustained notes (sine on the wave channels) */
void song_clear_instruments(void){
	for(u8 i=0;i<MAX_INST;i++) inst_default(i);
}

void song_clear_patterns(void){
	sr_fill(A_PAT,0,(u16)(MAX_PATTERNS*(u32)PAT_SIZE/2));
	sr_fill(A_PAT+(u16)(MAX_PATTERNS*(u32)PAT_SIZE/2),0,(u16)(MAX_PATTERNS*(u32)PAT_SIZE/2));
}

void song_store_header(void){
	u8 h[32];
	memset(h,0,sizeof(h));
	h[0]='U'; h[1]='Z'; h[2]='T'; h[3]='1';
	memcpy(&h[H_NAME],song_name,SONG_NAMELEN);
	h[H_LEN]=song_len;
	h[H_RESTART]=song_restart;
	h[H_SPEED]=song_speed;
	h[H_TEMPO]=song_tempo;
	h[H_NUMPAT]=pat_used_count();
	sr_write(A_HDR,h,sizeof(h));
}

void song_load_header(void){
	u8 h[32];
	sr_read(A_HDR,h,sizeof(h));
	memcpy(song_name,&h[H_NAME],SONG_NAMELEN);
	song_name[SONG_NAMELEN]=0;
	song_len=h[H_LEN]; if(song_len==0||song_len>MAX_ORDERS) song_len=1;
	song_restart=h[H_RESTART]; if(song_restart>=song_len) song_restart=0;
	song_speed=h[H_SPEED]; if(song_speed==0||song_speed>31) song_speed=6;
	song_tempo=h[H_TEMPO]; if(song_tempo<32) song_tempo=150;
}

void song_new(void){
	memset(song_name,0,sizeof(song_name));
	strcpy_P(song_name,PSTR("untitled"));
	song_len=1;
	song_restart=0;
	song_speed=6;
	song_tempo=150;
	sr_fill(A_ORDERS,0,MAX_ORDERS);
	song_clear_patterns();
	sr_wr(A_UNDO_PATNO,0xff);
	song_store_header();
}

void cell_get(u8 p,u8 row,u8 ch,cell_t* c){
	sr_read(pat_addr(p,row,ch),c,CELL_SIZE);
}

void cell_put(u8 p,u8 row,u8 ch,const cell_t* c){
	sr_write(pat_addr(p,row,ch),c,CELL_SIZE);
}

/* number of instruments up to the last non-empty one */
u8 inst_used_count(void){
	for(s8 i=MAX_INST-1;i>=0;i--){
		u32 a=inst_addr(i);
		if(sr_rd(a+INST_LEN)>2 || sr_rd(a+INST_NAME)!=0) return i+1;
	}
	return 0;
}

/* highest pattern used in the order list or containing data, +1 */
u8 pat_used_count(void){
	u8 n=0;
	for(u8 i=0;i<song_len;i++){ u8 p=order_get(i); if(p+1>n) n=p+1; }
	for(u8 p=MAX_PATTERNS-1;p>=n && p<MAX_PATTERNS;p--){
		u8 buf[32];
		for(u16 o=0;o<PAT_SIZE;o+=32){
			sr_read(A_PAT+((u32)p<<10)+o,buf,32);
			for(u8 k=0;k<32;k++) if(buf[k]) return p+1;
		}
		if(p==0) break;
	}
	return n;
}
