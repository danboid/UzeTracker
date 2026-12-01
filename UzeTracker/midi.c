/*
 *  UzeTracker - MIDI IN on the UART (31250 baud)
 *
 *  The kernel (UART=1) polls the USART during HSYNC and fills its RX ring
 *  buffer; here we parse the byte stream (running status, omni) and feed
 *  note on/off into the same note input path as the PS/2 music keyboard.
 *  Program change selects the current patch.
 */
#include "tracker.h"

u8 midi_activity;
static u8 m_status, m_data[2], m_count, m_need;

void midi_init(void){
	UBRR0H=0;
	UBRR0L=56;                             /* 28.63636MHz/(16*31250)-1 = 56.27 */
	UCSR0C=(1<<UCSZ01)|(1<<UCSZ00);        /* 8N1 */
	UCSR0B=(1<<RXEN0)|(1<<TXEN0);
	InitUartRxBuffer();
	m_status=0;
}

static void midi_msg(void){
	u8 t=m_status&0xf0;
	midi_activity=30;
	switch(t){
		case 0x90:
			if(m_data[1]) note_on(m_data[0],m_data[1],1);
			else note_off(m_data[0],1);
			break;
		case 0x80:
			note_off(m_data[0],1);
			break;
		case 0xc0:
			if(m_data[0]<MAX_INST) select_inst(m_data[0]);
			break;
	}
}

void midi_poll(void){
	s16 c;
	u8 guard=64;
	while(guard-- && (c=UartReadChar())>=0){
		u8 b=(u8)c;
		if(b>=0xf8) continue;               /* real-time: ignore */
		if(b&0x80){
			if(b>=0xf0){ m_status=0; continue; } /* sysex/system common: drop running status */
			m_status=b; m_count=0;
			u8 t=b&0xf0;
			m_need=(t==0xc0||t==0xd0)?1:2;
			continue;
		}
		if(!m_status) continue;
		m_data[m_count++]=b;
		if(m_count>=m_need){
			midi_msg();
			m_count=0;
		}
	}
	if(midi_activity) midi_activity--;
}
