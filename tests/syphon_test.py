"""Local Syphon integration. Run with the path to the standalone build tree."""
import os
from pathlib import Path
import subprocess
import sys

build = Path(sys.argv[1])
for height, mode in (("720", "still"), ("1080", "orbit"), ("1440", "particles"), ("2160", "particles")):
    args = [f"FL fixture {os.getpid()} {height}", height, mode]
    with subprocess.Popen([build / "master_rack_test", "--syphon", *args]) as server:
        try:
            subprocess.run([build / "syphon_client_test", *args], check=True, timeout=14)
            if server.wait(timeout=20):
                raise RuntimeError(f"Server failed in {mode}")
        finally:
            if server.poll() is None:
                server.terminate()
