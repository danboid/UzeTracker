/*
 *  UzeTracker - disk operations (SD card through UzeFS)
 *
 *   - songs:   *.UZT   (binary image of the song in SPI RAM)
 *   - patches: *.INC   (C source as used by Uzebox games, parsed and written)
 *   - export:  *.INC   (song in the kernel's MIDI music engine format)
 *
 *  UzeFS needs a 512 byte buffer only while a write call runs; we lend it
 *  rows 16-22 of the video RAM, made invisible through the display list.
 */
#include "tracker.h"
#include <string.h>
#include "uzefs/uzefs.h"

bool sd_ok;
char last_song_file[13];
static u8 dir_n, dir_sel, filt;   /* filt 0=UZT 1=INC 2=MID */
static const char exts[] PROGMEM = "UZT\0INC\0MID";
#define DIR_MAX 96
#define DIR_VIS 45

u16 export_render(void);

bool disk_mount(void){
	sd_ok = uzefs_mount()==UZEFS_OK;
	SpiRamInit();
	return sd_ok;
}

/*---------------------------------------------------------------------------
 * Low level helpers
 *-------------------------------------------------------------------------*/
static void lend_begin(void){
	ui_hide_rows(true);
	WaitVsync(1);
	uzefs_lend(LEND_BUF,1);   /* keep: batch small writes into whole sectors */
}

static void lend_end(void){
	uzefs_unlend();
	ui_clear_rows(16,7);
	ui_hide_rows(false);
	redraw|=RD_ALL;
}

static bool disk_err(uzefs_res r){
	if(r==UZEFS_OK) return false;
	char m[24];
	strcpy_P(m,PSTR("DISK ERROR "));
	m[11]='0'+r/10; m[12]='0'+r%10; m[13]=0;
	ui_status(m);
	return true;
}

/* copy n bytes between SPI RAM and a file (wr: SPI RAM -> file) */
static u16 sr_got;
static uzefs_res sr_file(u8 fh,u32 a,u16 n,bool wr){
	u8 buf[64]; u16 done; uzefs_res r;
	sr_got=0;
	while(n){
		u16 c=n>64?64:n;
		if(wr){ sr_read(a,buf,c); r=uzefs_write(fh,buf,c,&done); }
		else{ r=uzefs_read(fh,buf,c,&done); if(done) sr_write(a,buf,done); }   /* a length of 0 would write 64K */
		if(r) return r;
		sr_got+=done;
		if(done<c) break;
		a+=c; n-=c;
	}
	return UZEFS_OK;
}

/* buffered text writer */
static u8 w_fh;
static char wbuf[48];
static u8 wlen;
static uzefs_res w_err;

static void w_flush(void){
	u16 done;
	if(wlen && !w_err) w_err=uzefs_write(w_fh,(u8*)wbuf,wlen,&done);
	wlen=0;
}
static void w_putc(char c){ wbuf[wlen++]=c; if(wlen>=sizeof(wbuf)) w_flush(); }
static void w_puts_P(const char* s){ char c; while((c=pgm_read_byte(s++))) w_putc(c); }
static void w_puts(const char* s){ while(*s) w_putc(*s++); }
static void w_dec(s16 v){
	char b[7]; u8 n=0;
	if(v<0){ w_putc('-'); v=-v; }
	do{ b[n++]='0'+v%10; v/=10; }while(v);
	while(n) w_putc(b[--n]);
}
static void w_nl(void){ w_putc('\r'); w_putc('\n'); }

/* buffered reader */
static u8 r_fh;
static u8 rbuf[32];
static u8 rpos, rlen;
static s16 r_unget=-1;
static s16 r_getc(void){
	if(r_unget>=0){ s16 c=r_unget; r_unget=-1; return c; }
	if(rpos>=rlen){
		u16 done;
		if(uzefs_read(r_fh,rbuf,sizeof(rbuf),&done) || done==0) return -1;
		rlen=done; rpos=0;
	}
	return rbuf[rpos++];
}

/* "name" + ".EXT" -> 8.3 */
static void make_name(char* out,const char* base,const char* ext_P){
	u8 i=0;
	while(*base && i<8){ char c=*base++; if(c>='a'&&c<='z') c-=32; if(c!=' ' && c!='.') out[i++]=c; }
	out[i++]='.';
	strcpy_P(&out[i],ext_P);
}

static void base_of(const char* fname,char* out){
	u8 i=0;
	while(fname[i] && fname[i]!='.' && i<8){ out[i]=fname[i]; i++; }
	out[i]=0;
}

/*---------------------------------------------------------------------------
 * Directory
 *-------------------------------------------------------------------------*/
__attribute__((noinline)) static u32 dir_addr(u8 i){ return A_DIRLIST+((u16)i<<4); }
static void dir_name(u8 i,char* out){ sr_read(dir_addr(i),out,13); out[12]=0; }

static void dir_scan(void){
	uzefs_dir d; uzefs_info fi;
	dir_n=0; dir_sel=0;
	if(!sd_ok && !disk_mount()) return;
	if(uzefs_opendir(&d)) return;
	while(dir_n<DIR_MAX && uzefs_readdir(&d,&fi)==UZEFS_OK){
		if(fi.name[0]==0) break;
		if(fi.attr&(UZEFS_AM_DIR|UZEFS_AM_VOL)) continue;
		char* dot=strchr(fi.name,'.');
		if(!dot) continue;
		if(strcmp_P(dot+1,exts+filt*4)) continue;
		/* insert in name order */
		u8 pos=dir_n; char nm[13];
		while(pos && (dir_name(pos-1,nm),strcmp(nm,fi.name)>0)) sr_write(dir_addr(pos--),nm,13);
		sr_write(dir_addr(pos),fi.name,13);
		dir_n++;
	}
}

void diskop_enter(void){
	player_stop();
	rec_mode=0;
	dir_scan();
	if(!sd_ok) ui_status_P(PSTR("NO SD CARD - PRESS R"));
}

/* LOAD SAVE-SONG SAVE-PATCHES EXPORT NEW RESCAN, [SONGS][PATCHES][MIDI], EXIT, < > (page) */
static const u8 dk_btn[12][2] PROGMEM = {{24,4},{29,9},{39,12},{52,6},{59,3},{63,6},{1,7},{8,9},{17,6},{76,4},{70,1},{72,1}};

/* move the selection back or on by d names (a column or a page), staying in the list */
static void dir_page(bool back,u8 d){
	if(back) dir_sel = dir_sel>d?dir_sel-d:0;
	else{ u8 n=dir_sel+d; dir_sel = n<dir_n?n:(dir_n?dir_n-1:0); }
}

void diskop_draw(void){
	ui_clear_rows(7,PAT_VIS+1);
	ui_puts_P(1,7,PSTR("[SONGS][PATCHES][MIDI] LOAD SAVE SONG SAVE PATCHES EXPORT NEW RESCAN < >   EXIT"),0);
	for(u8 i=0;i<12;i++) if(i!=6+filt) ui_invert(pgm_read_byte(&dk_btn[i][0]),7,pgm_read_byte(&dk_btn[i][1]));
	u8 first=(dir_sel/DIR_VIS)*DIR_VIS;
	char nm[13];
	if(dir_n==0){
		ui_puts_P(2,PAT_Y0+1,PSTR("(no files)"),0);
	}
	for(u8 k=0;k<DIR_VIS && first+k<dir_n;k++){
		u8 i=first+k;
		u8 x=2+(k/PAT_VIS)*26, y=PAT_Y0+(k%PAT_VIS);
		dir_name(i,nm);
		ui_putsn(x,y,nm,12,i==dir_sel?INV:0);
	}
}

/*---------------------------------------------------------------------------
 * Song files
 *-------------------------------------------------------------------------*/
#define SONG_HDR_BYTES 0x2200   /* header + orders + instruments */

bool save_song_file(const char* name){
	u8 fh; uzefs_res r;
	player_stop();
	song_store_header();
	u8 np=sr_rd(A_HDR+H_NUMPAT);
	ui_status_P(PSTR("SAVING SONG..."));
	lend_begin();
	r=uzefs_open(&fh,name,UZEFS_O_WRITE|UZEFS_O_CREATE|UZEFS_O_TRUNC);
	if(!r){
		r=sr_file(fh,A_HDR,SONG_HDR_BYTES,true);
		for(u8 p=0;!r && p<np;p++) r=sr_file(fh,pat_base(p),PAT_SIZE,true);
		uzefs_res r2=uzefs_close(fh);
		if(!r) r=r2;
	}
	lend_end();
	if(disk_err(r)) return false;
	strcpy(last_song_file,name);
	song_dirty=false;
	ui_status_P(PSTR("SONG SAVED"));
	return true;
}

static bool load_song_file(const char* name){
	u8 fh; uzefs_res r;
	player_stop();
	r=uzefs_open(&fh,name,UZEFS_O_READ);
	if(disk_err(r)) return false;
	ui_status_P(PSTR("LOADING SONG..."));
	r=sr_file(fh,A_SCRATCH,SONG_HDR_BYTES,false);
	if(r || sr_got<SONG_HDR_BYTES || sr_rd(A_SCRATCH)!='U' || sr_rd(A_SCRATCH+3)!='1'){
		uzefs_close(fh);
		ui_status_P(PSTR("NOT A UZETRACKER SONG"));
		return false;
	}
	u8 np=sr_rd(A_SCRATCH+H_NUMPAT);
	if(np>MAX_PATTERNS){
		uzefs_close(fh);
		ui_status_P(PSTR("SONG NEEDS MORE SPI RAM"));
		return false;
	}
	sr_copy(A_HDR,A_SCRATCH,SONG_HDR_BYTES);
	song_clear_patterns();
	for(u8 p=0;!r && p<np;p++) r=sr_file(fh,pat_base(p),PAT_SIZE,false);
	uzefs_close(fh);
	song_load_header();
	cur_pos=0; cur_row=0; cur_pat=order_get(0);
	if(disk_err(r)) return false;
	strcpy(last_song_file,name);
	song_dirty=false;
	ui_status_P(PSTR("SONG LOADED"));
	return true;
}

/*---------------------------------------------------------------------------
 * Patches .inc writer
 *-------------------------------------------------------------------------*/
static void w_patchname(u8 i){
	w_puts_P(PSTR("patch"));
	if(i<10) w_putc('0');
	w_dec(i);
}

static bool save_patches_file(const char* name){
	u8 fh; uzefs_res r;
	u8 n=inst_used_count();
	if(n==0) n=1;
	ui_status_P(PSTR("SAVING PATCHES..."));
	lend_begin();
	r=uzefs_open(&fh,name,UZEFS_O_WRITE|UZEFS_O_CREATE|UZEFS_O_TRUNC);
	if(!r){
		w_fh=fh; wlen=0; w_err=0;
		w_puts_P(PSTR("// UzeTracker " VERSION_STR " patches\r\n\r\n"));
		for(u8 i=0;i<n;i++){
			u32 a=inst_addr(i);
			char nm[INST_NAMELEN+1];
			sr_read(a+INST_NAME,nm,INST_NAMELEN); nm[INST_NAMELEN]=0;
			u8 len=sr_rd(a+INST_LEN);
			if(nm[0]){ w_puts_P(PSTR("//")); w_puts(nm); w_nl(); }
			w_puts_P(PSTR("const char ")); w_patchname(i); w_puts_P(PSTR("[] PROGMEM ={")); w_nl();
			if(len<2) len=2;
			u8 k=0;
			while(k+2<len){
				u8 c[3]; sr_read(a+INST_STREAM+k,c,3);
				w_dec(c[0]); w_putc(',');
				if(c[1]<NUM_PC) w_puts_P(pc_names[c[1]]); else w_dec(c[1]);
				w_putc(','); w_dec(pc_signed(c[1])?(s16)(s8)c[2]:c[2]); w_putc(','); w_nl();
				k+=3;
			}
			w_puts_P(PSTR("0,PATCH_END")); w_nl();
			w_puts_P(PSTR("};")); w_nl(); w_nl();
			if(w_err) break;
		}
		w_puts_P(PSTR("const struct PatchStruct patches[] PROGMEM = {")); w_nl();
		for(u8 i=0;i<n;i++){
			u8 t=sr_rd(inst_addr(i)+INST_TYPE);
			w_putc('{'); w_dec(t>1?0:t); w_puts_P(PSTR(",0,")); w_patchname(i); w_puts_P(PSTR(",0,0}"));
			if(i<n-1) w_putc(',');
			w_nl();
		}
		w_puts_P(PSTR("};")); w_nl();
		w_flush();
		r=w_err;
		uzefs_res r2=uzefs_close(fh);
		if(!r) r=r2;
	}
	lend_end();
	if(disk_err(r)) return false;
	ui_status_P(PSTR("PATCHES SAVED"));
	return true;
}

/*---------------------------------------------------------------------------
 * Patches .inc parser
 *
 * Understands the usual layout:
 *     //INST: name
 *     const char patch00[] PROGMEM ={ 0,PC_WAVE,6, 0,PC_ENV_SPEED,-5, 0,PATCH_END };
 *     const struct PatchStruct patches[] PROGMEM = { {0,NULL,patch00,0,0}, ... };
 * The PatchStruct table decides patch numbers and types; without one the
 * arrays are numbered in the order they appear.
 *-------------------------------------------------------------------------*/
#define SC_DECL  (A_SCRATCH)            /* 96 x 128 */
#define SC_IDS   (A_SCRATCH+0x3000UL)   /* 96 x 16  */
#define SC_TBL   (A_SCRATCH+0x3800UL)   /* 64 x 2   */
#define DECL_MAX 96
#define TOK_EOF 0
#define TOK_ID  1
#define TOK_NUM 2
#define TOK_P   3

static char tok[24];
static s16  tokv;
static char cmt[INST_NAMELEN+1];
static bool cmt_valid;

static u8 next_tok(void){
	s16 c;
	bool bol=true;
	for(;;){
		c=r_getc();
		if(c<0) return TOK_EOF;
		if(c=='\n'){ bol=true; continue; }
		if(c==' '||c=='\t'||c=='\r') continue;
		if(c=='#' && bol){ while((c=r_getc())>=0 && c!='\n'); continue; }
		bol=false;
		if(c=='/'){
			s16 d=r_getc();
			if(d=='/'){
				u8 n=0;
				while((c=r_getc())>=0 && (c==' '||c=='\t'));
				while(c>=0 && c!='\n'){
					if(c!='\r' && n<INST_NAMELEN) cmt[n++]=c;
					c=r_getc();
				}
				while(n && cmt[n-1]==' ') n--;
				cmt[n]=0;
				cmt_valid=n>0;
				continue;
			}
			if(d=='*'){
				s16 p=0;
				while((c=r_getc())>=0){ if(p=='*' && c=='/') break; p=c; }
				continue;
			}
			r_unget=d;
			return TOK_P;
		}
		if(c=='"'||c=='\''){
			s16 q=c;
			while((c=r_getc())>=0 && c!=q){ if(c=='\\') r_getc(); }
			continue;
		}
		if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'){
			u8 n=0;
			while((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||(c>='0'&&c<='9')){
				if(n<sizeof(tok)-1) tok[n++]=c;
				c=r_getc();
			}
			tok[n]=0;
			r_unget=c;
			return TOK_ID;
		}
		if(c>='0'&&c<='9'){
			s16 v=0; u8 base=10;
			if(c=='0'){
				c=r_getc();
				if(c=='x'||c=='X'){ base=16; c=r_getc(); }
			}
			for(;;){
				s8 dv=-1;
				if(c>='0'&&c<='9') dv=c-'0';
				else if(base==16 && c>='a'&&c<='f') dv=c-'a'+10;
				else if(base==16 && c>='A'&&c<='F') dv=c-'A'+10;
				if(dv<0) break;
				v=v*base+dv;
				c=r_getc();
			}
			while(c=='u'||c=='U'||c=='l'||c=='L') c=r_getc();
			r_unget=c;
			tokv=v;
			return TOK_NUM;
		}
		tok[0]=c; tok[1]=0;
		return TOK_P;
	}
}

static void cp15(char* d){ strncpy(d,tok,15); d[15]=0; }

static bool load_patches_file(const char* name){
	u8 fh; uzefs_res r;
	r=uzefs_open(&fh,name,UZEFS_O_READ);
	if(disk_err(r)) return false;
	ui_status_P(PSTR("PARSING..."));
	r_fh=fh; rpos=rlen=0; r_unget=-1; cmt_valid=false;

	u8 depth=0, field=0, nd=0, nt=0, slen=0, etype=0;
	bool tbl=false, neg=false;
	char last[16], arr[16], ename[16];
	u32 da=SC_DECL;
	last[0]=arr[0]=ename[0]=0;

	for(;;){
		u8 t=next_tok();
		if(t==TOK_EOF) break;
		s16 v=tokv;
		if(t==TOK_P){
			switch(tok[0]){
				case '-': neg=true; break;
				case '[': if(!depth) strcpy(arr,last); break;
				case ';': if(!depth) tbl=false; break;
				case ',': field++; break;
				case '{':
					depth++; field=0;
					if(depth==1 && !tbl){
						/* start of a patch array */
						da=SC_DECL+(u16)nd*128; slen=0;
						char nm[INST_NAMELEN+16];
						memset(nm,0,sizeof(nm));
						strncpy(nm,cmt_valid?cmt:arr,INST_NAMELEN);
						strcpy(&nm[INST_NAMELEN],arr);
						if(nd<DECL_MAX){
							sr_write(da+INST_NAME,nm,INST_NAMELEN);
							sr_write(SC_IDS+(u16)nd*16,&nm[INST_NAMELEN],16);
						}
						cmt_valid=false;
					}
					break;
				case '}':
					if(!depth) break;
					depth--;
					if(depth==0 && !tbl && nd<DECL_MAX){
						/* whole commands up to PATCH_END, then <0,PATCH_END> */
						u8 c=0, noise=0;
						for(;c*3+2<=slen && c<(INST_MAXSTREAM-2)/3;c++){
							u8 k=sr_rd(da+INST_STREAM+c*3+1);
							if(k==PATCH_END) break;
							if(k==PC_NOISE_PARAMS) noise=1;
						}
						inst_set_len(da,c);
						sr_wr(da+INST_TYPE,noise);
						nd++;
					}else if(depth==1 && tbl && nt<MAX_INST){
						u8 k;
						char id[16];
						for(k=0;k<nd;k++){
							sr_read(SC_IDS+(u16)k*16,id,16);
							if(!strcmp(id,ename)) break;
						}
						sr_wr(SC_TBL+nt*2,k<nd?k:0xff);
						sr_wr(SC_TBL+nt*2+1,etype);
						nt++;
					}
					break;
			}
			continue;
		}
		if(t==TOK_ID){
			if(!depth){
				if(!strcmp_P(tok,PSTR("PatchStruct")) || !strcmp_P(tok,PSTR("Patch"))) tbl=true;
				cp15(last);
				continue;
			}
			if(tbl){ if(field==2) cp15(ename); continue; }
			v=0;
			if(!strcmp_P(tok,PSTR("PATCH_END"))) v=PATCH_END;
			for(u8 i=0;i<NUM_PC;i++) if(!strcmp_P(tok,pc_names[i])) v=i;
		}
		if(neg) v=-v;
		neg=false;
		if(tbl){ if(field==0) etype=v; }
		else if(depth==1 && nd<DECL_MAX && slen<INST_MAXSTREAM) sr_wr(da+INST_STREAM+slen++,(u8)v);
	}
	uzefs_close(fh);

	if(nd==0){ ui_status_P(PSTR("NO PATCHES FOUND")); return false; }

	/* copy into patch slots: table order if there is a table, else file order */
	for(u8 i=0;i<MAX_INST;i++) inst_default(i);
	u8 count = nt ? nt : (nd>MAX_INST?MAX_INST:nd);
	for(u8 i=0;i<count;i++){
		u8 k=i;
		if(nt){ k=sr_rd(SC_TBL+i*2); if(k==0xff) continue; }
		sr_copy(inst_addr(i),SC_DECL+(u16)k*128,INST_SIZE);
		if(nt) sr_wr(inst_addr(i)+INST_TYPE,sr_rd(SC_TBL+i*2+1));
	}
	char m[20];
	strcpy_P(m,PSTR("LOADED    PATCHES"));
	m[7]='0'+count/10; m[8]='0'+count%10;
	ui_status(m);
	select_inst(0);
	return true;
}

/*---------------------------------------------------------------------------
 * MIDI file import (.MID, format 0 or 1)
 *
 * The file is streamed from the card twice (no RAM/SPI RAM buffer, so there
 * is no file size limit): pass 1 finds which MIDI channels play notes, pass 2
 * writes the notes into patterns. Quantisation: 4 rows per quarter note,
 * speed 6, so the tracker tempo equals the MIDI BPM. The song can hold
 * 64 patterns x 64 rows = 4096 rows (1024 beats); later notes are dropped.
 *
 * Channel mapping: if only MIDI channels 1-4 play notes the file is taken as a
 * Uzebox-style file (channel n -> tracker channel n, channel 4 = noise with
 * the note number selecting the patch, as in the kernel). Otherwise the
 * first three melodic channels go to the wave channels and GM drums
 * (channel 10) to the noise channel. Program change selects the patch,
 * velocity < 127 becomes Cxx, note-off becomes OFF, tempo changes Fxx.
 *-------------------------------------------------------------------------*/
static u32 m_left;   /* bytes left in the current chunk */
static u8 mb(void){ if(m_left) m_left--; return (u8)r_getc(); }
static u32 mbe(u8 n){ u32 v=0; while(n--) v=(v<<8)|(u8)r_getc(); return v; }
static u32 mvar(void){ u32 v=0; u8 c,n=4; do{ c=mb(); v=(v<<7)|(c&0x7f); }while((c&0x80) && --n); return v; }
static void mskip(u32 n){ while(n-- && m_left) mb(); }
static u16 m_div;
/* tick -> row (4 rows per quarter note), 0xffff when past the last pattern */
static u16 m_row(u32 tick){
	u32 r=(tick*4+m_div/2)/m_div;
	return r<MAX_PATTERNS*PAT_ROWS ? (u16)r : 0xffff;
}

static bool load_midi_file(const char* name){
	u8 fh, map[16], prog[16], last[NUM_CH];
	u16 used=0, maxrow=0;
	bool trunc=false;
	cell_t c;

	memset(map,0xff,16);
	for(u8 pass=0;pass<2;pass++){
		if(disk_err(uzefs_open(&fh,name,UZEFS_O_READ))) return false;
		r_fh=fh; rpos=rlen=0; r_unget=-1;
		memset(prog,0,16); memset(last,0,NUM_CH);
		u32 id=mbe(4), hl=mbe(4);
		u16 fmt=mbe(2); (void)fmt; mbe(2); m_div=mbe(2);
		if(id!=0x4d546864UL || hl<6 || (m_div&0x8000) || m_div==0){
			uzefs_close(fh);
			ui_status_P(PSTR("NOT A MIDI FILE"));
			return false;
		}
		mbe(hl-6);
		for(;;){
			s16 c0=r_getc();
			if(c0<0) break;
			r_unget=c0;
			id=mbe(4); m_left=mbe(4);
			if(id!=0x4d54726bUL){ mskip(m_left); continue; }
			u32 tick=0; u8 st=0;
			while(m_left){
				tick+=mvar();
				u8 b=mb(), d1=b;
				if(b&0x80){ st=b; if(st<0xf0) d1=mb(); }
				if(st>=0xf0){
					u8 type = st==0xff ? mb() : 0;
					u32 l=mvar();
					if(st==0xff && type==0x51 && l==3 && pass){
						u32 us=0; for(u8 i=0;i<3;i++) us=(us<<8)|mb();
						u32 bpm=(60000000UL+us/2)/us;
						u8 t= bpm<32?32 : bpm>255?255 : bpm;
						if(tick==0) song_tempo=t;
						else{
							u16 row=m_row(tick);
							if(row!=0xffff){
								cell_get(row>>6,row&63,0,&c);
								if(!c.cmd && !c.param){ c.cmd=0xF; c.param=t; cell_put(row>>6,row&63,0,&c); }
							}
						}
					}else mskip(l);
					st=0;   /* no running status after meta/sysex */
					continue;
				}
				u8 t=st&0xf0, ch=st&15;
				u8 d2 = (t==0xc0||t==0xd0) ? 0 : mb();
				if(t==0xc0){ prog[ch]=d1&(MAX_INST-1); continue; }
				bool on = t==0x90 && d2;
				if(!pass){ if(on) used|=1<<ch; continue; }
				u8 tc=map[ch];
				if(tc>=NUM_CH || (t!=0x80 && t!=0x90)) continue;
				u16 row=m_row(tick);
				if(row==0xffff){ trunc=true; continue; }
				cell_get(row>>6,row&63,tc,&c);
				if(on){
					if(c.note && c.note!=NOTE_OFF) continue;   /* one note per cell */
					c.note=d1<12?d1+12:d1;
					c.inst=(tc==NOISE_CH ? d1&(MAX_INST-1) : prog[ch])+1;
					if(d2<127 && !c.cmd){ c.cmd=0xC; c.param=d2>>1; }
					last[tc]=d1;
				}else{
					if(c.note || last[tc]!=d1) continue;        /* only the sounding note */
					c.note=NOTE_OFF; last[tc]=0;
				}
				cell_put(row>>6,row&63,tc,&c);
				if(row>maxrow) maxrow=row;
			}
		}
		uzefs_close(fh);
		if(!pass){
			if(!used){ ui_status_P(PSTR("NO NOTES IN FILE")); return false; }
			song_new();
			if(!(used&0xfff0)){ for(u8 i=0;i<NUM_CH;i++) map[i]=i; }
			else{
				u8 k=0;
				for(u8 i=0;i<16;i++) if(used&(1<<i)){ if(i==9) map[9]=NOISE_CH; else if(k<3) map[i]=k++; }
			}
		}
	}
	song_len=(maxrow>>6)+1;
	for(u8 i=0;i<song_len;i++) order_set(i,i);
	base_of(name,song_name);
	last_song_file[0]=0;   /* CTRL+S must not overwrite the previous song */
	cur_pos=cur_row=cur_pat=0;
	ui_status_P(trunc?PSTR("CUT: OUT OF PATTERNS"):PSTR("MIDI IMPORTED"));
	return true;
}

/*---------------------------------------------------------------------------
 * Song export (.inc for the kernel's MIDI music engine)
 *-------------------------------------------------------------------------*/
static bool export_song_file(const char* fname){
	ui_status_P(PSTR("RENDERING SONG..."));
	u16 len=export_render();
	if(len==0){ ui_status_P(PSTR("SONG TOO LONG")); return false; }

	char ident[10];
	base_of(fname,ident);
	for(u8 i=0;ident[i];i++) if(ident[i]>='A'&&ident[i]<='Z') ident[i]+=32;

	u8 fh; uzefs_res r;
	ui_status_P(PSTR("WRITING..."));
	lend_begin();
	r=uzefs_open(&fh,fname,UZEFS_O_WRITE|UZEFS_O_CREATE|UZEFS_O_TRUNC);
	if(!r){
		w_fh=fh; wlen=0; w_err=0;
		w_puts_P(PSTR("// UzeTracker " VERSION_STR " song (MIDI engine): "));
		w_puts(song_name);
		w_nl();
		w_puts_P(PSTR("const char song_")); w_puts(ident);
		w_puts_P(PSTR("[] PROGMEM ={\r\n"));
		for(u16 i=0;i<len && !w_err;i++){
			w_dec(sr_rd(A_SCRATCH+i));
			if(i<len-1) w_putc(',');
			if((i&15)==15) w_nl();
		}
		w_nl();
		w_puts_P(PSTR("};\r\n"));
		w_flush();
		r=w_err;
		uzefs_res r2=uzefs_close(fh);
		if(!r) r=r2;
	}
	lend_end();
	if(disk_err(r)) return false;
	char m[40];
	strcpy_P(m,PSTR("EXPORTED "));
	ui_status(m);
	ui_dec(10,24,len,5,0);
	ui_puts_P(16,24,PSTR("BYTES"),0);
	return true;
}

/*---------------------------------------------------------------------------
 * UI
 *-------------------------------------------------------------------------*/
static bool ask_name(const char* prompt_P,const char* ext_P,char* fname){
	char base[9];
	base_of(last_song_file,base);
	ui_status_P(prompt_P);
	if(!text_input(20,24,base,8,true) || !base[0]) return false;
	make_name(fname,base,ext_P);
	return true;
}

/* before anything that replaces the song: q, or a warning if it has unsaved changes */
static bool ask_lose_P(const char* q){
	return ask_yes_no_P(song_dirty?PSTR("SONG NOT SAVED! LOSE CHANGES?"):q);
}

static void do_action(u8 a){
	char fn[13];
	if(!sd_ok && a!=5){ ui_status_P(PSTR("NO SD CARD")); return; }
	switch(a){
		case 0: /* load */
			if(dir_sel>=dir_n) return;
			dir_name(dir_sel,fn);
			if(filt==0){
				if(ask_lose_P(PSTR("LOAD SONG?"))) load_song_file(fn);
			}else if(filt==2){
				if(ask_lose_P(PSTR("IMPORT MIDI?"))){ ui_status_P(PSTR("IMPORTING...")); load_midi_file(fn); }
			}else{
				if(ask_yes_no_P(PSTR("LOAD PATCHES?"))) load_patches_file(fn);
			}
			break;
		case 1: if(ask_name(PSTR("SAVE SONG AS:"),PSTR("UZT"),fn) && save_song_file(fn)){ filt=0; dir_scan(); } break;
		case 2: if(ask_name(PSTR("SAVE PATCHES AS:"),PSTR("INC"),fn) && save_patches_file(fn)){ filt=1; dir_scan(); } break;
		case 3: if(ask_name(PSTR("EXPORT SONG AS:"),PSTR("INC"),fn) && export_song_file(fn)){ filt=1; dir_scan(); } break;
		case 4:
			if(ask_lose_P(PSTR("NEW SONG?"))){
				song_new(); cur_pos=cur_row=0; cur_pat=0; last_song_file[0]=0; song_dirty=false;
				ui_status_P(PSTR("NEW SONG"));
			}
			break;
		case 5: disk_mount(); dir_scan(); if(sd_ok) ui_status_P(PSTR("SD CARD MOUNTED")); else ui_status_P(PSTR("NO SD CARD")); break;
	}
	redraw|=RD_ALL;
}

void diskop_key(const kev_t* ev){
	u8 key=ev->key;
	switch(key){
		case K_UP:    if(dir_sel) dir_sel--; break;
		case K_DOWN:  if(dir_sel+1<dir_n) dir_sel++; break;
		case K_LEFT:  dir_page(true,PAT_VIS); break;
		case K_RIGHT: dir_page(false,PAT_VIS); break;
		case K_PGUP:  dir_page(true,DIR_VIS); break;
		case K_PGDN:  dir_page(false,DIR_VIS); break;
		case K_HOME:  dir_sel=0; break;
		case K_END:   dir_sel=dir_n?dir_n-1:0; break;
		case K_TAB:   filt=(filt+1)%3; dir_scan(); break;
		case K_ENTER: case K_KPENTER: case K_L: do_action(0); break;
		case K_S: do_action(1); break;
		case K_P: do_action(2); break;
		case K_X: do_action(3); break;
		case K_N: do_action(4); break;
		case K_R: do_action(5); break;
		default: return;
	}
	redraw|=RD_SCREEN;
}

void diskop_mouse(u8 x,u8 y,u8 btn){
	(void)btn;
	if(y==7){
		for(u8 i=0;i<12;i++){
			u8 bx=pgm_read_byte(&dk_btn[i][0]);
			if(x>=bx && x<bx+pgm_read_byte(&dk_btn[i][1])){
				if(i==9){ set_screen(SCREEN_PATTERN); return; }
				if(i>=10){ dir_page(i==10,DIR_VIS); break; }
				if(i>=6){ filt=i-6; dir_scan(); } else do_action(i);
			}
		}
		redraw|=RD_SCREEN;
		return;
	}
	if(y<PAT_Y0 || y>=PAT_Y0+PAT_VIS) return;
	u8 col=(x-2)/26; if(col>2) return;
	u8 i=(dir_sel/DIR_VIS)*DIR_VIS + col*PAT_VIS + (y-PAT_Y0);
	if(i>=dir_n) return;
	if(i==dir_sel) do_action(0);
	else dir_sel=i;
	redraw|=RD_SCREEN;
}

/* at start-up: load PATCHES.INC from the card if there is one */
void diskop_autoload(void){
	u8 fh;
	if(sd_ok && uzefs_open(&fh,"PATCHES.INC",UZEFS_O_READ)==UZEFS_OK){
		uzefs_close(fh);
		load_patches_file("PATCHES.INC");
	}
}
