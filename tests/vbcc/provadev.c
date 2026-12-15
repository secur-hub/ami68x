/* Talks to prova.device (68k code from DEVS:) with DoIO and SendIO. */
#include <exec/types.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <exec/errors.h>
#include <proto/exec.h>
#include <stdio.h>

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    char buf[40];
    BYTE err;

    if (OpenDevice("prova.device", 1, (struct IORequest *)io, 0) == 0) printf("unita' 1 aperta?!\n");
    else printf("unita' 1 rifiutata\n");
    err = OpenDevice("prova.device", 0, (struct IORequest *)io, 0);
    if (err) { printf("prova.device non aperto (%d)\n", err); return 10; }
    printf("device: %s v%d, aperture %d\n", io->io_Device->dd_Library.lib_Node.ln_Name,
           io->io_Device->dd_Library.lib_Version, io->io_Device->dd_Library.lib_OpenCnt);
    io->io_Command = CMD_READ; io->io_Data = buf; io->io_Length = sizeof buf;
    err = DoIO((struct IORequest *)io);
    printf("DoIO: errore %d, letti %ld: %s\n", err, io->io_Actual, buf);
    io->io_Command = CMD_WRITE;
    printf("CMD_WRITE: errore %d\n", DoIO((struct IORequest *)io));
    io->io_Command = CMD_READ; io->io_Length = 5; buf[0] = 0;
    SendIO((struct IORequest *)io);
    WaitIO((struct IORequest *)io);
    buf[io->io_Actual] = 0;
    printf("SendIO+WaitIO: %s\n", buf);
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return 0;
}
