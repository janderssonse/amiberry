"""QUIT at a debugger stop must save the stopped CPU, not the next frame."""

import os
from pathlib import Path
import socket
import sys
import tempfile

from cpu_thread_live_test import rom_image, saved_counter, words
from ipc_actions_test import Connection, Emulator, HEADLESS_SDL_ENV


def check_quit(binary, work, exact):
    rom = work / "counter.rom"
    # MOVEQ #0,D0; ADDQ.L #1,D0; MOVE.L D0,$8004; BRA.S back to ADDQ.
    rom.write_bytes(rom_image(words(0x7000, 0x5280, 0x23c0, 0, 0x8004, 0x60f6)))
    state = work / "quit.uss"
    env = dict(os.environ, HOME=str(work), XDG_RUNTIME_DIR=str(work),
               XDG_CONFIG_HOME=str(work), XDG_DATA_HOME=str(work),
               AMIBERRY_HOME_DIR=str(work), **HEADLESS_SDL_ENV)
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        port = listener.getsockname()[1]
    emu = Emulator(binary, env, model="A500", options=(
        f"kickstart_rom_file={rom}", f"statefile_quit={state}",
        "cpu_compatible=true", f"cpu_cycle_exact={exact}", f"cpu_memory_cycle_exact={exact}",
        "debugging_features=gdbserver", f"gdb_port={port}"))
    try:
        ipc = Connection(emu.endpoint)
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=5) as client:
                # Wait for the stop reply before sampling the counter.
                client.sendall(b"$?#3f")
                with client.makefile("rb") as stream:
                    reply = stream.read(5)
                    if reply[:3] not in (b"+$S", b"+$T"):
                        raise AssertionError(f"no debugger stop: {reply!r}")
                reply = ipc.request("GET_CPU_REGS")
                if not reply.startswith("OK\t"):
                    raise AssertionError(reply)
                regs = dict(field.split("=", 1) for field in reply.split("\t")[1:])
                stopped = int(regs["D0"], 16)
                if not stopped:
                    raise AssertionError(f"counter did not start: {regs}")
                reply = ipc.request("READ_MEM\t0x8004\t4")
                if not reply.startswith("OK\t"):
                    raise AssertionError(reply)
                stopped_ram = int(reply.split("\t")[1])
                if ipc.request("QUIT") != "OK" or emu.proc.wait(10):
                    raise AssertionError("QUIT failed")
        finally:
            ipc.close()
        saved, memory = saved_counter(state)
        if (saved, memory) != (stopped, stopped_ram):
            raise AssertionError(f"cycle_exact={exact}: stopped D0={stopped}, RAM={stopped_ram}; "
                                 f"saved D0={saved}, RAM={memory}")
    finally:
        emu.kill()


if __name__ == "__main__":
    for mode in ("true", "false"):
        with tempfile.TemporaryDirectory() as directory:
            check_quit(sys.argv[1], Path(directory), mode)
