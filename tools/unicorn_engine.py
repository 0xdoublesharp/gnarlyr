"""Build the worktree's ARM-only Unicorn library without changing the Python installation."""
import hashlib
import os
from pathlib import Path
import platform
import subprocess
import tarfile
import tempfile
import urllib.request


VERSION = "2.1.4"
SOURCE = ("https://files.pythonhosted.org/packages/b2/1b/"
          "b4248aa8422e86de690cf8e85cf8feae4c33405a097d1ebe71570bdaa6f5/unicorn-2.1.4.tar.gz")
SHA256 = "00567a70e323f749b419cd86bee4f9115beab7ebba32194581c090cbb7c59cff"
PATCH = Path(__file__).with_name("unicorn-arm.patch")
LIBRARY = "libunicorn.2.dylib" if platform.system() == "Darwin" else "libunicorn.so.2"


def library_path(build):
    digest = hashlib.sha256(SHA256.encode() + PATCH.read_bytes()).hexdigest()[:16]
    return build.resolve() / "unicorn" / f"{platform.machine()}-{digest}" / LIBRARY


def select(build, env):
    if "LIBUNICORN_PATH" in env or env.get("ECHO_UNICORN") == "stock":
        return
    library = library_path(build)
    if library.is_file():
        env["LIBUNICORN_PATH"] = str(library.parent)
        env["ECHO_EXPECT_UNICORN"] = str(library)
        print(f"Using ARM Unicorn {VERSION} from {library.parent}", flush=True)


def unpack(directory):
    archive = directory / "unicorn.tar.gz"
    with urllib.request.urlopen(SOURCE, timeout=60) as response:
        data = response.read()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError("Unicorn source checksum mismatch")
    archive.write_bytes(data)
    with tarfile.open(archive) as package:
        package.extractall(directory, filter="data")
    source = directory / f"unicorn-{VERSION}" / "src"
    subprocess.run(["patch", "-p1", "-i", str(PATCH.resolve())], cwd=source, check=True)
    return source


def setup(firmware, env, python):
    if platform.system() == "Darwin":
        env = dict(env, ARCHFLAGS=f"-arch {platform.machine()}")
    library = library_path(firmware / "build")
    if library.is_file():
        check_engine(firmware, env, python, library)
        print(f"Reusing {library}")
        return
    library.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=library.parent) as work:
        output = Path(work) / "build"
        source = unpack(Path(work))
        subprocess.run(["cmake", "-S", source, "-B", output, "-DUNICORN_ARCH=arm",
                        "-DCMAKE_BUILD_TYPE=Release", "-DUNICORN_BUILD_TESTS=OFF",
                        "-DUNICORN_INSTALL=OFF"], check=True, env=env)
        subprocess.run(["cmake", "--build", output, "--target", "unicorn"], check=True, env=env)
        check_engine(firmware, env, python, output / LIBRARY)
        os.replace((output / LIBRARY).resolve(), library)
    print(f"Installed {library}")


def check_engine(firmware, env, python, library):
    check = firmware / "tests/emulator/test_unicorn.py"
    subprocess.run([python, check], check=True,
                   env=dict(env, LIBUNICORN_PATH=str(library.parent), ECHO_EXPECT_UNICORN=str(library)))
