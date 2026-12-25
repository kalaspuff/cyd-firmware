"""PlatformIO runs this before a build: it writes the version from git to a header, when it changed."""

import pathlib
import subprocess

Import("env")  # noqa: F821

git = subprocess.run(
    ["git", "describe", "--always", "--dirty", "--tags", "--exclude=latest"],
    cwd=env.subst("$PROJECT_DIR"),  # noqa: F821
    capture_output=True,
    text=True,
)
header = pathlib.Path(env.subst("$BUILD_DIR"), "generated", "version.h")  # noqa: F821
text = f'#define FIRMWARE_VERSION "{git.stdout.strip() or "unknown"}"\n'
if not header.exists() or header.read_text() != text:
    header.parent.mkdir(parents=True, exist_ok=True)
    header.write_text(text)
env.Append(CPPPATH=[str(header.parent)])  # noqa: F821
