/*
 *  UzeTracker - SNES mouse or joypad on controller port 1 (pointer)
 *
 *  Kernel controller reading is off (CONTROLLERS_VSYNC_READ=0); port 1 is read
 *  here once per frame. Mouse = signature bit 15, buttons 0x200 left / 0x100
 *  right, extended word low byte X, high byte Y (sign+magnitude). The pointer
 *  is the mode 80 text cursor (inverts the character under it).
 */
#include "tracker.h"

#define MOUSE_SIG     0x8000U
#define MOUSE_LEFT    0x0200U
#define MOUSE_RIGHT   0x0100U

u8 mouse_x=40, mouse_y=12;
bool mouse_present;
u8 mouse_buttons;
static u16 px=40*8, py=12*8;     /* pixel position */
static m80_cursor_tdef cursor;
static u8 cur_dummy;

/* The mode 80 core restores the cursor cell at the end of every frame, even
   when the cursor is inactive, so the struct must always exist and point
   somewhere harmless while the mouse is absent. */
void mouse_init(void){
	cursor.active=false;
	cursor.bakaddr=&cur_dummy;
	m80_cursor=&cursor;
}

static u16 m_joy, m_ext;

/*
 * Foreground controller reader with the hardware-tested (Hyperkin) timing of
 * Fear Campaign / UzeVBP: latch 1.6us, sample right after the clock falls,
 * ~6.6us after each rising edge, 1.6us gap before the 16 extended mouse bits.
 * Standard word: first bit -> bit 0; extended word: first bit -> bit 15.
 * Called from the main loop right after WaitVsync (not from the interrupt,
 * where ~220us of bit-banging would be too long).
 */
#define W200() asm volatile("lpm\n\tlpm\n\t")
static void waitn(u8 n){ while(n--) W200(); }

static u16 read16(bool ext){
	u16 w=0;
	for(u8 i=0;i<16;i++){
		if(ext) w<<=1; else w>>=1;
		JOYPAD_OUT_PORT&=~_BV(JOYPAD_CLOCK_PIN);
		if((JOYPAD_IN_PORT&_BV(JOYPAD_DATA1_PIN))==0) w|= ext?1:0x8000;
		JOYPAD_OUT_PORT|=_BV(JOYPAD_CLOCK_PIN);
		waitn(33);
	}
	return w;
}

static void port1_read(void){
	JOYPAD_OUT_PORT|=_BV(JOYPAD_LATCH_PIN);
	waitn(8);
	JOYPAD_OUT_PORT&=~_BV(JOYPAD_LATCH_PIN);
	m_joy=read16(false);
	m_ext=0;
	if(m_joy&MOUSE_SIG){ waitn(8); m_ext=read16(true); }
}

static u8 rep;   /* joypad auto-repeat counter */
u8 joy_pressed;  /* SELECT / L / R this frame (MB_SELECT, MB_L, MB_R) */

__attribute__((noinline)) u8 mouse_update(void){
	u16 joy,ext;
	u8 pressed=0, b=0, lr=0;
	joy_pressed=0;

	port1_read();
	joy=m_joy; ext=m_ext;
	if(!joy) rep=0;     /* buttons released: the next press acts at once */
	/* the kernel's soft reset combo; its own joypad read (CONTROLLERS_VSYNC_READ) is off */
	if(joy==(BTN_START|BTN_SELECT|BTN_Y|BTN_B)) SoftReset();

	if(joy&MOUSE_SIG){
		/* SNES mouse */
		u8 dx=ext&0x7f, dy=(ext>>8)&0x7f;
		if(ext&0x80){ px = px>dx ? px-dx : 0; } else { px+=dx; }
		if(ext&0x8000){ py = py>dy ? py-dy : 0; } else { py+=dy; }
		if(joy&MOUSE_LEFT) b|=MB_LEFT;
		if(joy&MOUSE_RIGHT) b|=MB_RIGHT;
	}else if(joy){
		/* joypad: D-pad moves the pointer one character (auto-repeat, Y = 4),
		   A = left click, B = right click, START = ESC, SELECT = play / stop song,
		   L / R = pattern number -/+ (auto-repeat) */
		if(joy&(BTN_UP|BTN_DOWN|BTN_LEFT|BTN_RIGHT|BTN_SL|BTN_SR)){
			if(rep==0 || (rep>=15 && !(rep&3))){
				if(joy&BTN_SL) lr|=MB_L;
				if(joy&BTN_SR) lr|=MB_R;
				u8 st=(joy&BTN_Y)?32:8;
				if(joy&BTN_LEFT) px = px>st ? px-st : 0;
				if(joy&BTN_RIGHT) px+=st;
				if(joy&BTN_UP) py = py>st ? py-st : 0;
				if(joy&BTN_DOWN) py+=st;
			}
			rep++;
		}else rep=0;
		if(joy&BTN_A) b|=MB_LEFT;
		if(joy&BTN_B) b|=MB_RIGHT;
		if(joy&BTN_START) b|=MB_START;
		if(joy&BTN_SELECT) b|=MB_SELECT;
	}else if(!mouse_present){
		return 0;
	}
	if(px>SCR_W*8-1) px=SCR_W*8-1;
	if(py>SCR_H*8-1) py=SCR_H*8-1;
	if(!mouse_present){ mouse_present=true; cursor.blinkrate=255; redraw|=RD_PANEL; }
	mouse_x=px>>3;
	mouse_y=py>>3;
	pressed=b&~mouse_buttons;
	mouse_buttons=b;
	if(pressed&MB_START) kbd_push_key(K_ESC);
	joy_pressed=lr|(pressed&MB_SELECT);
	pressed&=MB_LEFT|MB_RIGHT;

	cursor.x=mouse_x;
	cursor.y=mouse_y;
	cursor.currdelay=100;   /* never blink */
	cursor.state=0x80;
	cursor.active=true;
	return pressed;
}
