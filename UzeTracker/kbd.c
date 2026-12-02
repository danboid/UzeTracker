/*
 *  UzeTracker - raw PS/2 keyboard driver
 *
 *  Talks to the Uzebox keyboard interface (Uzebus protocol, controller port 2)
 *  exactly like the kernel's keyboard.c (as used by UzeboxPC), but decodes
 *  scancode set 2 into raw make/break events so that the tracker can see key
 *  releases (needed to use the keyboard as a music keyboard) and can tell left
 *  and right modifier keys apart (ProTracker uses Right Alt/Ctrl/Shift for
 *  play song / play pattern / record).
 */
#include <avr/interrupt.h>
#include "tracker.h"

#define KB_SEND_END 0x01

#define Wait200ns() asm volatile("lpm\n\tlpm\n\t");
#define Wait100ns() asm volatile("lpm\n\t");

#ifndef KBD_READS_PER_FRAME
	#define KBD_READS_PER_FRAME 1  /* kernel keyboard.c warns faster polling may lose keys */
#endif

#define KQ_SIZE 16
static kev_t kq[KQ_SIZE];
static volatile u8 kq_in, kq_out;

volatile u8 kbd_mods;
volatile bool kbd_seen;
static u8 kb_ext, kb_up, kb_skip;
static u8 held[8];   /* currently held non-modifier keys, for repeat detection */

/* Same bus transaction as kernel keyboard.c:_ReadKey(KB_SEND_END) */
static u8 kb_read(void){
	u8 data=0, command=KB_SEND_END, i;

	JOYPAD_OUT_PORT&=~(_BV(JOYPAD_CLOCK_PIN));
	JOYPAD_OUT_PORT|=_BV(JOYPAD_LATCH_PIN);
	Wait200ns(); Wait200ns(); Wait200ns(); Wait200ns(); Wait200ns();
	JOYPAD_OUT_PORT&=~(_BV(JOYPAD_LATCH_PIN));
	JOYPAD_OUT_PORT|=_BV(JOYPAD_CLOCK_PIN);
	Wait200ns(); Wait200ns(); Wait200ns(); Wait200ns(); Wait200ns();

	for(i=0;i<8;i++){
		data<<=1;
		if(command&0x80) JOYPAD_OUT_PORT|=_BV(JOYPAD_LATCH_PIN);
		else JOYPAD_OUT_PORT&=~(_BV(JOYPAD_LATCH_PIN));
		JOYPAD_OUT_PORT&=~(_BV(JOYPAD_CLOCK_PIN));
		command<<=1;
		Wait100ns();
		if((JOYPAD_IN_PORT&(1<<JOYPAD_DATA2_PIN))!=0) data|=1;
		JOYPAD_OUT_PORT|=_BV(JOYPAD_CLOCK_PIN);
	}
	JOYPAD_OUT_PORT&=~(_BV(JOYPAD_LATCH_PIN));
	return data;
}

static u8 mod_bit(u8 key){
	switch(key){
		case K_LSHIFT: return KM_LSHIFT;
		case K_RSHIFT: return KM_RSHIFT;
		case K_LCTRL:  return KM_LCTRL;
		case K_RCTRL:  return KM_RCTRL;
		case K_LALT:   return KM_LALT;
		case K_RALT:   return KM_RALT;
		case K_LWIN:   return KM_LWIN;
		case K_RWIN:   return KM_RWIN;
	}
	return 0;
}

static void push(u8 key,u8 flags){
	u8 n=(kq_in+1)&(KQ_SIZE-1);
	if(n==kq_out) return; /* full: drop */
	kq[kq_in].key=key;
	kq[kq_in].flags=flags;
	kq[kq_in].mods=kbd_mods;
	kq_in=n;
}

static void decode(u8 sc){
	u8 key,i,m;

	if(kb_skip){ kb_skip--; return; }
	if(sc==0xe0){ kb_ext=1; return; }
	if(sc==0xe1){ kb_skip=7; return; }          /* Pause: no break code */
	if(sc==0xf0){ kb_up=1; return; }
	if(sc==0xaa || sc==0xfa || sc==0xfe || sc==0x00 || sc==0xff){ kb_ext=kb_up=0; return; }
	if(kb_ext && (sc==0x12 || sc==0x59)){ kb_ext=kb_up=0; return; } /* fake shifts */

	if(sc==0x83) sc=0x02;    /* F7 */
	key = kb_ext ? (0x80|sc) : sc;
	kbd_seen=true;

	m=mod_bit(key);
	if(kb_up){
		if(m) kbd_mods&=~m;
		for(i=0;i<8;i++) if(held[i]==key) held[i]=0;
		push(key,KEV_UP);
	}else{
		u8 flags=0;
		if(m){
			if(kbd_mods&m) flags=KEV_REPEAT;
			kbd_mods|=m;
		}else{
			u8 freeSlot=0xff;
			for(i=0;i<8;i++){
				if(held[i]==key){ flags=KEV_REPEAT; break; }
				if(held[i]==0 && freeSlot==0xff) freeSlot=i;
			}
			if(!flags && freeSlot!=0xff) held[freeSlot]=key;
		}
		push(key,flags);
	}
	kb_ext=kb_up=0;
}

/* Called from the pre-VSYNC user callback (must not be interrupted). */
void kbd_vsync(void){
	for(u8 i=0;i<KBD_READS_PER_FRAME;i++){
		u8 sc=kb_read();
		if(sc==0) break;
		decode(sc);
	}
}

/* a key press from elsewhere (joypad START = ESC); the queue is also filled in VSYNC */
void kbd_push_key(u8 key){
	u8 s=SREG; cli();
	push(key,0);
	SREG=s;
}

bool kbd_get(kev_t* ev){
	if(kq_in==kq_out) return false;
	*ev=kq[kq_out];
	kq_out=(kq_out+1)&(KQ_SIZE-1);
	return true;
}

/* ascii for text entry */
static const u8 asc_tab[][3] PROGMEM = {
	{K_A,'a','A'},{K_B,'b','B'},{K_C,'c','C'},{K_D,'d','D'},{K_E,'e','E'},{K_F,'f','F'},
	{K_G,'g','G'},{K_H,'h','H'},{K_I,'i','I'},{K_J,'j','J'},{K_K,'k','K'},{K_L,'l','L'},
	{K_M,'m','M'},{K_N,'n','N'},{K_O,'o','O'},{K_P,'p','P'},{K_Q,'q','Q'},{K_R,'r','R'},
	{K_S,'s','S'},{K_T,'t','T'},{K_U,'u','U'},{K_V,'v','V'},{K_W,'w','W'},{K_X,'x','X'},
	{K_Y,'y','Y'},{K_Z,'z','Z'},
	{K_1,'1','!'},{K_2,'2','@'},{K_3,'3','#'},{K_4,'4','$'},{K_5,'5','%'},
	{K_6,'6','^'},{K_7,'7','&'},{K_8,'8','*'},{K_9,'9','('},{K_0,'0',')'},
	{K_SPACE,' ',' '},{K_MINUS,'-','_'},{K_EQUAL,'=','+'},{K_COMMA,',','<'},
	{K_PERIOD,'.','>'},{K_SLASH,'/','?'},{K_SEMI,';',':'},{K_QUOTE,'\'','"'},
	{K_LBRACK,'[','{'},{K_RBRACK,']','}'},{K_BSLASH,'\\','|'},{K_BQUOTE,'`','~'},
};

char kbd_ascii(u8 key,u8 mods){
	for(u8 i=0;i<sizeof(asc_tab)/3;i++){
		if(pgm_read_byte(&asc_tab[i][0])==key)
			return pgm_read_byte(&asc_tab[i][(mods&KM_SHIFT)?2:1]);
	}
	return 0;
}

s8 kbd_hex(u8 key){
	char c=kbd_ascii(key,0);
	if(c>='0' && c<='9') return c-'0';
	if(c>='a' && c<='f') return c-'a'+10;
	return -1;
}
