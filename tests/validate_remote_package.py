"""Exercise git package + external-component loading from an unpublished snapshot.

Only the test subprocess rewrites the upstream git URL to the temporary repo.
No repository, remote, or global git settings are changed; nothing is published.
"""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="growbud-remote-") as directory:
    base = Path(directory)
    repo = base / "snapshot"
    repo.mkdir()
    shutil.copy2(ROOT / "growbud.yaml", repo)
    shutil.copytree(ROOT / "components/growbud", repo / "components/growbud", ignore=shutil.ignore_patterns("__pycache__"))
    shutil.copytree(ROOT / "packages", repo / "packages")
    def git(*args):
        subprocess.run(["git", "-C", str(repo), *args], check=True, capture_output=True)
    git("init", "-b", "main")
    git("add", ".")
    git("-c", "user.name=GrowBud validation", "-c", "user.email=validation@example.invalid", "commit", "-m", "Validation snapshot")
    env = os.environ.copy()
    env.update(GIT_CONFIG_COUNT="1", GIT_CONFIG_KEY_0=f"url.{repo.as_uri()}.insteadOf",
               GIT_CONFIG_VALUE_0="https://github.com/precisionfarms/growbud")
    # Both forms (with/without .git) used by ESPHome must target the snapshot.
    env.update(GIT_CONFIG_COUNT="2", GIT_CONFIG_KEY_1=f"url.{repo.as_uri()}.insteadOf",
               GIT_CONFIG_VALUE_1="https://github.com/precisionfarms/growbud.git")
    template = (ROOT / "tests/growbud_test_device.yaml").read_text().replace(
        "growbud_component_source: ../components", "growbud_component_source: github://precisionfarms/growbud@main")
    for enabled in (False, True):
        files = ["growbud.yaml"]
        if enabled:
            files += ["packages/refill-relay.yaml", "packages/refill-high-water.yaml", "packages/refill-supply-low.yaml"]
        package = f"growbud:\n    url: {repo.as_uri()}\n    ref: main\n    files: {files}"
        path = base / ("enabled.yaml" if enabled else "disabled.yaml")
        path.write_text(template.replace("growbud: !include ../growbud.yaml", package))
        result = subprocess.run([str(ROOT / ".venv/bin/esphome"), "config", str(path)], env=env,
                                capture_output=True, text=True, cwd=ROOT)
        if result.returncode:
            raise SystemExit(result.stdout + result.stderr)
        print(f"PASS git package + external component snapshot, refill={'enabled' if enabled else 'disabled'}", flush=True)
