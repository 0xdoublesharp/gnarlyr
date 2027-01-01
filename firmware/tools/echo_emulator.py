import sys

from player_emulator import __path__, audio, fat_volume, machine, native_mode, session

for module in (audio, fat_volume, machine, session):
    sys.modules[__name__ + "." + module.__name__.split(".")[-1]] = module
