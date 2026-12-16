import os


def native_mode():
    return os.environ.get("PLAYER_EMU_NATIVE", os.environ.get("ECHO_EMU_NATIVE"))
