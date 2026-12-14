"""Build and run deterministic host tests against the pinned ESPHome headers."""
from pathlib import Path
import subprocess
import tempfile
import esphome

root = Path(__file__).resolve().parents[1]
esp = Path(esphome.__file__).parent
with tempfile.TemporaryDirectory(prefix="growbud-tests-") as directory:
    for name in ("growbud_component_test", "timezone_semantics", "refill_state_test"):
        binary = str(Path(directory) / name)
        sources = [root / "tests" / f"{name}.cpp", esp / "core/time.cpp",
                   esp / "components/time/posix_tz.cpp"]
        if name != "timezone_semantics":
            sources += [root / "components/growbud/growbud.cpp",
                        root / "components/growbud/refill_state.cpp"]
        subprocess.run(["clang++", "-std=c++20", "-DUSE_HOST", "-ffunction-sections",
                        "-fdata-sections", f"-I{root}", f"-I{esp.parent}",
                        *map(str, sources), "-Wl,-dead_strip", "-o", binary], check=True)
        subprocess.run([binary], check=True)
        print(f"PASS {name}", flush=True)
