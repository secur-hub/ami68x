/* Sound: audio.device (channel allocation, a synchronous write, two
 * channels at once, PERVOL, AbortIO of an endless write, WAITCYCLE),
 * ahi.device (two linked writes) and the AHI library functions with a
 * sound hook and a player hook.  The output is checked as a WAV file. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <devices/audio.h>
#include <utility/hooks.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <clib/alib_protos.h>
#include <stdio.h>
#include <string.h>

/* from AHI's devices/ahi.h */
typedef LONG Fixed;
typedef Fixed sposition;
struct AHIAudioCtrl { APTR ahiac_UserData; };
struct AHISampleInfo { ULONG ahisi_Type; APTR ahisi_Address; ULONG ahisi_Length; };
struct AHISoundMessage { UWORD ahism_Channel; };
struct AHIRequest {
    struct IOStdReq ahir_Std;
    UWORD ahir_Version, ahir_Pad1;
    ULONG ahir_Private[2];
    ULONG ahir_Type, ahir_Frequency;
    Fixed ahir_Volume, ahir_Position;
    struct AHIRequest *ahir_Link;
};
#define AHI_TagBase TAG_USER
#define AHIA_AudioID (AHI_TagBase + 1)
#define AHIA_MixFreq (AHI_TagBase + 2)
#define AHIA_Channels (AHI_TagBase + 3)
#define AHIA_Sounds (AHI_TagBase + 4)
#define AHIA_SoundFunc (AHI_TagBase + 5)
#define AHIA_PlayerFunc (AHI_TagBase + 6)
#define AHIA_PlayerFreq (AHI_TagBase + 7)
#define AHIC_Play (AHI_TagBase + 80)
#define AHIDB_Name ((AHI_TagBase | 0x8000) + 109)    /* AHI_TagBaseR */
#define AHIDB_Bits (AHI_TagBase + 110)
#define AHIDB_BufferLen (AHI_TagBase + 122)
#define AHI_DEFAULT_ID 0
#define AHI_NO_UNIT 255
#define AHIST_M8S 0
#define AHIST_M16S 1
#define AHIST_SAMPLE 0
#define AHISF_IMM 1
#define CLIB_AHI_PROTOS_H
#include <proto/ahi.h>

struct Library *AHIBase;

static BYTE onda[32];                    /* one period of a square-ish wave */
static WORD ahibuf[2][4410];

static ULONG suoni, tick;
static ULONG __saveds funz_suono(__reg("a0") struct Hook *h, __reg("a2") struct AHIAudioCtrl *a, __reg("a1") struct AHISoundMessage *m)
{
    suoni++;
    return 0;
}
static ULONG __saveds funz_player(__reg("a0") struct Hook *h, __reg("a2") struct AHIAudioCtrl *a, __reg("a1") APTR m)
{
    tick++;
    return 0;
}

int main(void)
{
    struct MsgPort *porta = CreateMsgPort();
    struct IOAudio *io = (struct IOAudio *)CreateIORequest(porta, sizeof(struct IOAudio));
    struct IOAudio *io2 = (struct IOAudio *)CreateIORequest(porta, sizeof(struct IOAudio));
    struct IOAudio *io3 = (struct IOAudio *)CreateIORequest(porta, sizeof(struct IOAudio));
    static UBYTE canali[] = { 1, 8, 2, 4 };
    BYTE *chip = AllocMem(32, MEMF_CHIP);
    int i, err;

    for (i = 0; i < 32; i++) onda[i] = i < 16 ? 100 : -100;
    CopyMem(onda, chip, 32);

    /* allocate a left channel while opening */
    io->ioa_Request.io_Message.mn_Node.ln_Pri = 0;
    io->ioa_Data = canali;
    io->ioa_Length = sizeof canali;
    err = OpenDevice("audio.device", 0, (struct IORequest *)io, 0);
    printf("audio.device: errore %d, canali %lx\n", err, (ULONG)io->ioa_Request.io_Unit);

    /* 0.3 s at 3546895/254 = 13964 samples/s, 32 per period: 436 Hz */
    io->ioa_Request.io_Command = CMD_WRITE;
    io->ioa_Request.io_Flags = ADIOF_PERVOL;
    io->ioa_Data = (UBYTE *)chip;
    io->ioa_Length = 32;
    io->ioa_Period = 254;
    io->ioa_Volume = 64;
    io->ioa_Cycles = 131;
    err = DoIO((struct IORequest *)io);
    printf("scrittura sincrona: errore %d\n", err);

    /* two channels at once: a second allocation for the right side */
    *io2 = *io;
    io2->ioa_Request.io_Command = ADCMD_ALLOCATE;
    io2->ioa_Request.io_Flags = ADIOF_NOWAIT;
    io2->ioa_Data = canali + 2;
    io2->ioa_Length = 2;
    err = DoIO((struct IORequest *)io2);
    printf("secondo canale: errore %d, canali %lx\n", err, (ULONG)io2->ioa_Request.io_Unit);
    io->ioa_Request.io_Command = CMD_WRITE;
    io->ioa_Request.io_Flags = ADIOF_PERVOL;
    io->ioa_Data = (UBYTE *)chip;
    io->ioa_Cycles = 131;
    io2->ioa_Request.io_Command = CMD_WRITE;
    io2->ioa_Request.io_Flags = ADIOF_PERVOL;
    io2->ioa_Data = (UBYTE *)chip;
    io2->ioa_Length = 32;
    io2->ioa_Period = 127;               /* 873 Hz */
    io2->ioa_Volume = 64;
    io2->ioa_Cycles = 262;
    BeginIO((struct IORequest *)io);
    BeginIO((struct IORequest *)io2);
    printf("in corso: %s\n", CheckIO((struct IORequest *)io) ? "no" : "si");
    WaitIO((struct IORequest *)io);
    WaitIO((struct IORequest *)io2);
    printf("due canali: errori %d %d\n", io->ioa_Request.io_Error, io2->ioa_Request.io_Error);

    /* an endless write, a WAITCYCLE, a PERVOL, then AbortIO */
    io->ioa_Cycles = 0;
    io->ioa_Period = 508;                /* 218 Hz */
    SendIO((struct IORequest *)io);
    *io3 = *io;
    io3->ioa_Request.io_Command = ADCMD_WAITCYCLE;
    io3->ioa_Request.io_Flags = 0;
    err = DoIO((struct IORequest *)io3);
    printf("waitcycle: errore %d\n", err);
    Delay(5);
    io3->ioa_Request.io_Command = ADCMD_PERVOL;
    io3->ioa_Period = 508;
    io3->ioa_Volume = 32;
    DoIO((struct IORequest *)io3);
    Delay(5);
    AbortIO((struct IORequest *)io);
    err = WaitIO((struct IORequest *)io);
    printf("scrittura infinita interrotta: errore %d\n", err);
    io3->ioa_Request.io_Command = ADCMD_FREE;
    DoIO((struct IORequest *)io3);
    io2->ioa_Request.io_Command = ADCMD_FREE;
    DoIO((struct IORequest *)io2);
    CloseDevice((struct IORequest *)io);

    /* ahi.device: two linked 0.1 s writes of a 16-bit 1000 Hz sine, at 44100 Hz */
    {
        struct AHIRequest *a1 = (struct AHIRequest *)CreateIORequest(porta, sizeof(struct AHIRequest));
        struct AHIRequest *a2 = (struct AHIRequest *)CreateIORequest(porta, sizeof(struct AHIRequest));
        static const WORD seno[44] = { 0, 4653, 9211, 13582, 17679, 21418, 24722, 27525, 29770, 31413, 32420, 32767,
                                       32420, 31413, 29770, 27525, 24722, 21418, 17679, 13582, 9211, 4653, 0, -4653,
                                       -9211, -13582, -17679, -21418, -24722, -27525, -29770, -31413, -32420, -32767,
                                       -32420, -31413, -29770, -27525, -24722, -21418, -17679, -13582, -9211, -4653 };
        int k;
        for (k = 0; k < 4410; k++) { ahibuf[0][k] = seno[k % 44] / 2; ahibuf[1][k] = seno[k % 44] / 2; }
        a1->ahir_Version = 4;
        err = OpenDevice("ahi.device", 0, (struct IORequest *)a1, 0);
        printf("ahi.device: errore %d\n", err);
        *a2 = *a1;
        a1->ahir_Std.io_Command = CMD_WRITE;
        a1->ahir_Std.io_Data = ahibuf[0];
        a1->ahir_Std.io_Length = sizeof ahibuf[0];
        a1->ahir_Type = AHIST_M16S;
        a1->ahir_Frequency = 44100;
        a1->ahir_Volume = 0x10000;
        a1->ahir_Position = 0x8000;
        a1->ahir_Link = NULL;
        *a2 = *a1;
        a2->ahir_Std.io_Data = ahibuf[1];
        a2->ahir_Link = a1;
        SendIO((struct IORequest *)a1);
        SendIO((struct IORequest *)a2);
        WaitIO((struct IORequest *)a1);
        printf("prima finita, seconda in corso: %s\n", CheckIO((struct IORequest *)a2) ? "no" : "si");
        WaitIO((struct IORequest *)a2);
        printf("ahi collegate: errori %d %d, attuali %ld\n", a1->ahir_Std.io_Error, a2->ahir_Std.io_Error, a2->ahir_Std.io_Actual);
        CloseDevice((struct IORequest *)a1);
    }

    /* the AHI library: one channel, a looping 8-bit sound, sound and player hooks */
    {
        struct AHIRequest *ar = (struct AHIRequest *)CreateIORequest(porta, sizeof(struct AHIRequest));
        struct AHIAudioCtrl *ctrl;
        struct AHISampleInfo si;
        struct Hook hs, hp;
        char nome[64];
        ULONG bit = 0;
        memset(&hs, 0, sizeof hs); memset(&hp, 0, sizeof hp);
        hs.h_Entry = (ULONG (*)())funz_suono;
        hp.h_Entry = (ULONG (*)())funz_player;
        ar->ahir_Version = 4;
        err = OpenDevice("ahi.device", AHI_NO_UNIT, (struct IORequest *)ar, 0);
        AHIBase = (struct Library *)ar->ahir_Std.io_Device;
        AHI_GetAudioAttrs(AHI_DEFAULT_ID, NULL, AHIDB_Name, (ULONG)nome, AHIDB_BufferLen, sizeof nome, AHIDB_Bits, (ULONG)&bit, TAG_DONE);
        printf("modo AHI: %s, %ld bit\n", nome, bit);
        ctrl = AHI_AllocAudio(AHIA_AudioID, AHI_DEFAULT_ID, AHIA_MixFreq, 44100, AHIA_Channels, 1, AHIA_Sounds, 1,
                              AHIA_SoundFunc, (ULONG)&hs, AHIA_PlayerFunc, (ULONG)&hp, AHIA_PlayerFreq, 50 << 16, TAG_DONE);
        si.ahisi_Type = AHIST_M8S;
        si.ahisi_Address = chip;
        si.ahisi_Length = 32;
        printf("AllocAudio %s, LoadSound %ld\n", ctrl ? "ok" : "fallita", AHI_LoadSound(0, AHIST_SAMPLE, &si, ctrl));
        AHI_SetFreq(0, 32 * 660, ctrl, AHISF_IMM);                    /* 660 Hz */
        AHI_SetVol(0, 0x10000, 0x8000, ctrl, AHISF_IMM);
        AHI_SetSound(0, 0, 0, 0, ctrl, AHISF_IMM);
        {
            /* the player runs at 50 Hz: as many ticks as fiftieths of a second
               went by (a busy machine may sleep longer than asked) */
            struct DateStamp t0, t1;
            LONG passati;
            DateStamp(&t0);
            AHI_ControlAudio(ctrl, AHIC_Play, TRUE, TAG_DONE);
            Delay(25);                                               /* 0.5 s */
            AHI_ControlAudio(ctrl, AHIC_Play, FALSE, TAG_DONE);
            DateStamp(&t1);
            passati = (t1.ds_Minute - t0.ds_Minute) * 3000 + t1.ds_Tick - t0.ds_Tick;
            if (tick >= 20 && tick + 4 >= passati * 3 / 4 && tick <= passati + 4)
                printf("hook del suono: %s, tick del player: al passo\n", suoni > 200 ? "molti" : "pochi");
            else
                printf("hook del suono: %s, tick del player: sbagliati (%lu in %ld/50 s)\n", suoni > 200 ? "molti" : "pochi",
                       tick, passati);
        }
        AHI_FreeAudio(ctrl);
        CloseDevice((struct IORequest *)ar);
    }
    FreeMem(chip, 32);
    printf("fine\n");
    return 0;
}
