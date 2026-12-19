; A WHDLoad Slave of ami68x's own for Paula's ADKCON and filter
; (tests/run_whd.sh, with tests/wavmod.py on the WAV of AMI68X_WHDWAV):
; channel 1 plays a square wave (8 bytes, period 200: 2216.8 Hz), and
; channel 0 drives it (one word a period of 20000 colour clocks: 5.6 ms).
; Custom1 picks the case:
;   1  USE0P1: the periods 200 and 400 by turns (2216.8 and 1108.4 Hz)
;   2  USE0V1: the volumes 64 and 16 by turns
;   3  USE0V1 and USE0P1: volume 64, period 200, volume 16, period 400
;   4  no modulation, channel 0 plays the square wave, the power LED on
;      (CIA-A PA1 low): the low-pass filter
;   5  a sound effect as games play it: channel 1 started on 256 words of
;      the square wave, and at once (no wait) the block to repeat written,
;      one silent word: the 256 words play once, then silence
; Channel 0 is never heard when it modulates. Built with vasm
; (vasmm68k_mot -Fhunkexe -nosym). It ends with TDREASON_OK.

resload_Abort		= 4
resload_Control		= 52

TDREASON_OK		= -1
WHDLTAG_CUSTOM1_GET	= $88000007

BASEMEM	= $10000
SND	= $4000			; 8 bytes of square wave
MOD	= $4100			; channel 0's words
SIL	= $4400			; a silent word (Custom1=5)

	section	slave,code

base	moveq	#-1,d0			; ws_Security
	rts
	dc.b	"WHDLOADS"		; ws_ID
	dc.w	19			; ws_Version
	dc.w	(1<<1)			; ws_Flags: NoError
	dc.l	BASEMEM			; ws_BaseMemSize
	dc.l	0			; ws_ExecInstall
	dc.w	start-base		; ws_GameLoader
	dc.w	0			; ws_CurrentDir
	dc.w	0			; ws_DontCache
	dc.b	0			; ws_keydebug
	dc.b	$59			; ws_keyexit = F10
	dc.l	0			; ws_ExpMem
	dc.w	name-base		; ws_name
	dc.w	copy-base		; ws_copy
	dc.w	info-base		; ws_info
	dc.w	0			; ws_kickname
	dc.l	0			; ws_kicksize
	dc.w	0			; ws_kickcrc
	dc.w	0			; ws_config

name	dc.b	"ami68x Paula ADKCON and filter test",0
copy	dc.b	"ami68x",0
info	dc.b	"tests/whd/audio.s",0
	even

start	move.l	a0,a5			; A5 = resload
	clr.l	-(a7)
	clr.l	-(a7)
	pea	WHDLTAG_CUSTOM1_GET
	move.l	a7,a0
	jsr	(resload_Control,a5)
	move.l	(4,a7),d7		; D7 = Custom1
	lea	(12,a7),a7
	lea	$dff000,a6
	move.w	#$7fff,($9a,a6)
	move.w	#$7fff,($96,a6)
	move.w	#$00ff,($9e,a6)		; ADKCON: no modulation

	move.l	#$7f7f7f7f,SND
	move.l	#$80808080,SND+4
	lea	MOD,a0
	lea	(m_per,pc),a1
	cmp.l	#2,d7
	bne.s	.m1
	lea	(m_vol,pc),a1
.m1	cmp.l	#3,d7
	bne.s	.m2
	lea	(m_both,pc),a1
.m2	move.l	(a1)+,(a0)+
	move.l	(a1)+,(a0)+

	move.l	#SND,($b0,a6)		; AUD1LC
	move.w	#4,($b4,a6)		; AUD1LEN
	move.w	#200,($b6,a6)		; AUD1PER
	move.w	#64,($b8,a6)		; AUD1VOL
	cmp.l	#5,d7
	bne.s	.n5
	lea	SND,a0			; the effect: 256 words of square wave
	moveq	#63,d0
.f5	move.l	#$7f7f7f7f,(a0)+
	move.l	#$80808080,(a0)+
	dbf	d0,.f5
	clr.l	SIL
	move.w	#256,($b4,a6)		; AUD1LEN
	move.w	#$8202,($96,a6)		; DMAEN AUD1EN
	move.l	#SIL,($b0,a6)		; at once: the block to repeat
	move.w	#1,($b4,a6)
	bra	.play
.n5	cmp.l	#4,d7
	bne.s	.mod
	move.l	#SND,($a0,a6)		; the filter: channel 0 the same, the LED on
	move.w	#4,($a4,a6)
	move.w	#200,($a6,a6)
	move.w	#64,($a8,a6)
	move.w	#0,($b8,a6)		; channel 1 silent
	bset	#1,$bfe201		; CIA-A DDRA: PA1 an output
	bclr	#1,$bfe001		; PA1 low: the LED on
	move.w	#$8201,($96,a6)		; DMAEN AUD0EN
	bra.s	.play
.mod	move.l	#MOD,($a0,a6)		; AUD0LC
	move.w	#4,($a4,a6)		; AUD0LEN: 4 words
	move.w	#20000,($a6,a6)		; AUD0PER: a word every 5.6 ms
	move.w	#64,($a8,a6)
	move.w	#$8010,d0		; USE0P1
	cmp.l	#2,d7
	bne.s	.a1
	move.w	#$8001,d0		; USE0V1
.a1	cmp.l	#3,d7
	bne.s	.a2
	move.w	#$8011,d0		; both
.a2	move.w	d0,($9e,a6)		; ADKCON
	move.w	#$8203,($96,a6)		; DMAEN AUD0EN AUD1EN

.play	move.l	#40000,d1		; about 100 ms of sound
.wait	subq.l	#1,d1
	bne.s	.wait
	move.w	#$0003,($96,a6)
	pea	TDREASON_OK
	jmp	(resload_Abort,a5)

m_per	dc.w	200,400,200,400
m_vol	dc.w	64,16,64,16
m_both	dc.w	64,200,16,400
