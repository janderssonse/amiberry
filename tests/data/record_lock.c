/* AmigaDOS guest for check_record_lock in ipc_actions_test.py.
 * m68k-amigaos-gcc -nostdlib -Os -s -o record_lock.bin record_lock.c
 */
#include <dos/dosextens.h>
#include <dos/record.h>
#include <proto/dos.h>
#include <proto/exec.h>

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;

/* The compiler can place string constants before the first function. */
__asm__(".text\nbra.w _start");

int start(void)
{
    SysBase = *(struct ExecBase **)4;
    DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37);
    if (!DOSBase)
        return 20;
    BPTR holder = Open("DH0:data", MODE_OLDFILE);
    BPTR waiter = Open("DH0:data", MODE_OLDFILE);
    struct MsgPort *reply = CreateMsgPort();
    struct StandardPacket packet = {0};
    struct DosPacket *request = &packet.sp_Pkt;
    LONG released;
    const char *error = "could not open test handles or reply port\n";
    if (!holder || !waiter || !reply)
        goto done;

    error = "initial lock failed\n";
    if (!LockRecord(holder, 0, 1, REC_EXCLUSIVE_IMMED, 0))
        goto done;

    /* Send the blocking request asynchronously. The same handler port
     * receives it before the unlock, so no delay is needed. */
    struct FileHandle *fh = BADDR(waiter);
    request->dp_Link = &packet.sp_Msg;
    packet.sp_Msg.mn_Node.ln_Name = (char *)request;
    request->dp_Type = ACTION_LOCK_RECORD;
    request->dp_Arg1 = fh->fh_Arg1;
    request->dp_Arg3 = 1;   /* one byte at offset zero */
    request->dp_Arg4 = REC_EXCLUSIVE;
    request->dp_Arg5 = 100; /* timeout in ticks */
    SendPkt(request, fh->fh_Type, reply);
    released = UnLockRecord(holder, 0, 1);
    WaitPort(reply);
    GetMsg(reply);

    if (!released)
        error = "holder could not unlock\n";
    else if (!request->dp_Res1)
        error = "queued lock returned failure\n";
    else if (LockRecord(holder, 0, 1, REC_EXCLUSIVE_IMMED, 0) || IoErr() != ERROR_LOCK_COLLISION)
        error = "expected collision with waiter\n";
    else if (!UnLockRecord(waiter, 0, 1))
        error = "waiter could not unlock\n";
    else if (!LockRecord(holder, 0, 1, REC_EXCLUSIVE_IMMED, 0))
        error = "holder could not reacquire lock\n";
    else if (LockRecord(waiter, 0, 1, REC_EXCLUSIVE, 10) || IoErr() != ERROR_LOCK_TIMEOUT)
        error = "expected lock timeout\n";
    else if (!UnLockRecord(holder, 0, 1))
        error = "timeout lost the original lock\n";
    else
        error = NULL;
done:
    if (reply) DeleteMsgPort(reply);
    if (holder) Close(holder);
    if (waiter) Close(waiter);
    PutStr(error ? error : "PASS\n");
    Flush(Output());
    CloseLibrary((struct Library *)DOSBase);
    return error ? 20 : 0;
}
