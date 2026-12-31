"""Play the level that build_bot_level.py made, with its enemies.

Usage: python -I play_bot_level.py <bfbc2_recomp.exe> <test game folder>
                                   [--user-data DIR] [-- <port options>]

Prototype for docs/Implementation/Bots.md. It starts MP_006CQ directly, the
way tests start a mission. The game then believes that it is in the campaign:
its menus show no multiplayer panels, and it crashes when the player dies.
This script therefore keeps the menus' single-player flag at 0 for as long as
the game runs. A real implementation would do that inside the port.

Saves and settings go to a folder of their own, not to the player's.
"""
import argparse
import ctypes
import pathlib
import subprocess
import sys
import time
from ctypes import wintypes

LEVEL = 'MP_006CQ'
GUEST_MEMORY = 0x100000000
MENU_POINTER = 0x83CA2298
SINGLE_PLAYER_FLAG = 0x41AB0
VM_ACCESS = 0x0008 | 0x0010 | 0x0020  # operate on, read and write memory

kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
kernel32.OpenProcess.restype = wintypes.HANDLE
kernel32.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
kernel32.CloseHandle.argtypes = (wintypes.HANDLE,)
for function in (kernel32.ReadProcessMemory, kernel32.WriteProcessMemory):
    function.argtypes = (wintypes.HANDLE, ctypes.c_uint64, ctypes.c_void_p,
                         ctypes.c_size_t, ctypes.c_void_p)


def read(process, address, size):
    buffer = ctypes.create_string_buffer(size)
    if kernel32.ReadProcessMemory(process, GUEST_MEMORY + address, buffer,
                                  size, None):
        return buffer.raw
    return None


def clear_flag(process):
    pointer = read(process, MENU_POINTER, 4)
    menu = int.from_bytes(pointer, 'big') if pointer else 0
    if menu and read(process, menu + SINGLE_PLAYER_FLAG, 1) == b'\1':
        kernel32.WriteProcessMemory(
            process, GUEST_MEMORY + menu + SINGLE_PLAYER_FLAG, b'\0', 1, None)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('exe', type=pathlib.Path)
    parser.add_argument('game', type=pathlib.Path)
    parser.add_argument('--user-data', type=pathlib.Path)
    parser.add_argument('options', nargs='*', help='more options for the port')
    arguments = parser.parse_args()
    game = arguments.game.resolve()
    user = (arguments.user_data or game.parent / (game.name + '-user')).resolve()
    package = f'dist/xenon/levels/{LEVEL.lower()}/level-00.fbrb'
    if not (game / package).is_file():
        sys.exit(f'{game} has no {package}')

    settings = user / 'bot-level'
    settings.mkdir(parents=True, exist_ok=True)
    (settings / 'XenonGameSettings.cfg').write_text(
        'Client.LoadMenu false\n'
        'Client.IsMultiplayer true\n'
        f'Server.Level Levels/{LEVEL}\n'
        f'Client.Level Levels/{LEVEL}\n', encoding='ascii', newline='\r\n')
    game_process = subprocess.Popen(
        [arguments.exe.resolve(), f'--game_data_root={game}',
         f'--user_data_root={user}', f'--gameplay_test_settings_root={settings}',
         f'--log_file={user / "bot-level.log"}', '--skip_splash=true',
         '--auto_start_campaign=true', '--auto_skip_mission_intro=false',
         f'--package_overlay_level=levels/{LEVEL.lower()}', *arguments.options],
        cwd=user)
    handle = kernel32.OpenProcess(VM_ACCESS, False, game_process.pid)
    try:
        while game_process.poll() is None:
            clear_flag(handle)
            time.sleep(0.05)
    except KeyboardInterrupt:
        game_process.terminate()
        game_process.wait()
    finally:
        kernel32.CloseHandle(handle)
    if game_process.returncode:
        print(f'The game ended with code {game_process.returncode}; see '
              f'{user / "bot-level.log"}')


if __name__ == '__main__':
    main()
