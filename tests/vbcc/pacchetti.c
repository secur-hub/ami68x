/* DOS packets sent straight to a filehandle's handler, the way
 * asyncio.library reads files: SendPkt + WaitPort, and DoPkt. */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    BPTR f;
    struct FileHandle *fh;
    struct MsgPort *rp = CreateMsgPort();
    struct StandardPacket *sp = AllocMem(sizeof *sp, MEMF_PUBLIC | MEMF_CLEAR);
    char buf[32];
    LONG r;

    f = Open("pacchetti.txt", MODE_NEWFILE);
    Write(f, "Amiga, pacchetti DOS e asyncio", 30);
    Close(f);
    f = Open("pacchetti.txt", MODE_OLDFILE);
    fh = BADDR(f);
    sp->sp_Msg.mn_Node.ln_Name = (char *)&sp->sp_Pkt;
    sp->sp_Pkt.dp_Link = &sp->sp_Msg;
    sp->sp_Pkt.dp_Type = ACTION_READ;
    sp->sp_Pkt.dp_Arg1 = fh->fh_Arg1;
    sp->sp_Pkt.dp_Arg2 = (LONG)buf;
    sp->sp_Pkt.dp_Arg3 = 5;
    SendPkt(&sp->sp_Pkt, fh->fh_Type, rp);
    WaitPort(rp);
    GetMsg(rp);
    buf[sp->sp_Pkt.dp_Res1 > 0 ? sp->sp_Pkt.dp_Res1 : 0] = 0;
    printf("ACTION_READ: %ld byte \"%s\"\n", sp->sp_Pkt.dp_Res1, buf);
    r = DoPkt(fh->fh_Type, ACTION_SEEK, fh->fh_Arg1, 7, OFFSET_BEGINNING, 0, 0);
    printf("ACTION_SEEK: posizione precedente %ld\n", r);
    sp->sp_Pkt.dp_Arg3 = 9;
    sp->sp_Pkt.dp_Arg2 = (LONG)buf;
    sp->sp_Pkt.dp_Type = ACTION_READ;
    sp->sp_Pkt.dp_Port = rp;
    PutMsg(fh->fh_Type, &sp->sp_Msg);          /* the raw way */
    WaitPort(rp);
    GetMsg(rp);
    buf[sp->sp_Pkt.dp_Res1 > 0 ? sp->sp_Pkt.dp_Res1 : 0] = 0;
    printf("dopo il seek: \"%s\"\n", buf);
    printf("filesystem: %s\n", DoPkt(fh->fh_Type, ACTION_IS_FILESYSTEM, 0, 0, 0, 0, 0) ? "si" : "no");
    r = DoPkt(fh->fh_Type, 12345, 0, 0, 0, 0, 0);
    printf("azione sconosciuta: %ld, IoErr %ld\n", r, IoErr());
    Close(f);
    DeleteFile("pacchetti.txt");
    FreeMem(sp, sizeof *sp);
    DeleteMsgPort(rp);
    return 0;
}
