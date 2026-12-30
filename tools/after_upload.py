"""PlatformIO hook for the two EnvMon Matter USB upload targets."""
from pathlib import Path
import shutil
import subprocess
import time

Import("env")


def create_label(source, target, env):
    # PlatformIO resolves auto-detected ports during upload. Never guess a
    # second port here, particularly when several boards are connected.
    port = env.subst("$UPLOAD_PORT")
    root = Path(env.subst("$PROJECT_DIR"))
    uv = shutil.which("uv")
    if not uv and Path("/opt/homebrew/bin/uv").is_file():
        uv = "/opt/homebrew/bin/uv"
    try:
        if not port:
            raise RuntimeError("PlatformIO did not report the upload port")
        if not uv:
            raise RuntimeError("Install uv and add it to PATH")
        # Wait for the ROM loader to hand the USB interface back to Arduino.
        time.sleep(2.5)
        subprocess.run(
            [uv, "run", "--python", "3.13", "tools/label.py", port],
            cwd=root, check=True, timeout=120,
        )
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        print(f"Firmware uploaded, but label generation failed: {error}")
        print(f"Retry without flashing: uv run --python 3.13 tools/label.py {port or '<port>'}")
        return 1


env.AddPostAction("upload", env.VerboseAction(create_label, "Generating EnvMon label..."))
