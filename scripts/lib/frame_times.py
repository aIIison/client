"""Times a running Portal 2's frames from outside, for scripts/bench.ps1 (-Capture counter, Windows).

frame_times.py <pid> <seconds> <file.csv>

It reads the engine's own frame count (the client's gpGlobals->framecount, docs/re/fixes.md) out of the game's memory,
over and over, and writes down when it went up. So it sees the stock game and the client alike, puts nothing into
either, and works for a game nobody sees.
"""
import ctypes
import re
import struct
import sys
import time
from ctypes import wintypes

QUERY_AND_READ = 0x0400 | 0x0010
MODULES_32_BIT = 1

# "51 A1 [? ? ? ?] 53 56 57 8B F9 8B": gpGlobals (src/source_sdk/client/globals.h).
GLOBALS = re.compile(rb'\x51\xA1(....)\x53\x56\x57\x8B\xF9\x8B', re.DOTALL)

kernel32 = ctypes.WinDLL('kernel32')
psapi = ctypes.WinDLL('psapi')
kernel32.OpenProcess.restype = wintypes.HANDLE
kernel32.ReadProcessMemory.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p]
psapi.EnumProcessModulesEx.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD]
psapi.GetModuleFileNameExW.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_wchar_p, wintypes.DWORD]


def find_client(game):
    """The game's client.dll: where it is in memory, and its file."""
    modules, size = (ctypes.c_void_p * 1024)(), wintypes.DWORD()
    psapi.EnumProcessModulesEx(game, modules, ctypes.sizeof(modules), ctypes.byref(size), MODULES_32_BIT)

    for module in modules[:size.value // ctypes.sizeof(ctypes.c_void_p)]:
        path = ctypes.create_unicode_buffer(1024)
        psapi.GetModuleFileNameExW(game, module, path, len(path))
        if path.value.lower().endswith('\\portal2\\bin\\client.dll'):
            return module, path.value

    sys.exit('the game has no client.dll')


def read_number(game, address):
    number = ctypes.c_uint32()
    if not kernel32.ReadProcessMemory(game, address, ctypes.byref(number), 4, None):
        sys.exit(f'the game\'s memory at {address:#x} can\'t be read')

    return number.value


def find_frame_count(game):
    """Where the engine's frame count is."""
    base, path = find_client(game)
    with open(path, 'rb') as file:
        image = file.read()

    found = GLOBALS.findall(image)
    if len(found) != 1:
        sys.exit(f'gpGlobals matches {len(found)} times in {path}')

    # the code names an address of the image as it was linked.
    header = struct.unpack_from('<I', image, 0x3C)[0]
    linked_at = struct.unpack_from('<I', image, header + 0x34)[0]
    pointer = struct.unpack('<I', found[0])[0] - linked_at + base

    return read_number(game, pointer) + 4


def time_frames(game, frame_count, seconds):
    """When each frame of the next seconds began, in nanoseconds."""
    now, read = time.perf_counter_ns, kernel32.ReadProcessMemory
    number = ctypes.c_uint32(read_number(game, frame_count))
    where, into, last, starts = ctypes.c_void_p(frame_count), ctypes.byref(number), number.value, []
    end = now() + int(seconds * 1e9)

    while (moment := now()) < end:
        read(game, where, into, 4, None)
        if number.value != last:
            last = number.value
            starts.append(moment)

    return starts


def main():
    pid, seconds, path = int(sys.argv[1]), float(sys.argv[2]), sys.argv[3]
    game = kernel32.OpenProcess(QUERY_AND_READ, False, pid)
    if not game:
        sys.exit(f'process {pid} can\'t be read')

    starts = time_frames(game, find_frame_count(game), seconds)
    with open(path, 'w', encoding='ascii') as file:
        file.write('start_ns,frame_ms\n')
        for start, following in zip(starts, starts[1:]):
            file.write(f'{start},{(following - start) / 1e6:.4f}\n')


main()
