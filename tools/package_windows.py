"""Build a licensed, relocatable Windows x64 ZIP from an MSYS2 UCRT64 Release build."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def run(*args, **kwargs):
    result = subprocess.run([str(arg) for arg in args], text=True, encoding="utf-8",
                            errors="replace", stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, **kwargs)
    if result.returncode:
        raise RuntimeError(f"Command failed ({result.returncode}): {args}\n{result.stdout}")
    return result.stdout.strip()


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def collect_licenses(stage, prefix):
    msys_root = prefix.parent
    packages = {}
    dlls = sorted(stage.glob("*.dll"))
    print(f"Collecting licenses for {len(dlls)} runtime DLLs.", flush=True)
    for dll in dlls:
        source = prefix / "bin" / dll.name
        if not source.is_file() or digest(source) != digest(dll):
            raise RuntimeError(f"DLL is not from the selected UCRT64 installation: {dll.name}")
    query_env = os.environ.copy()
    query_env["LC_ALL"] = "C"
    ownership = run("pacman", "-Qo", *("/ucrt64/bin/" + dll.name for dll in dlls), env=query_env)
    for line in ownership.splitlines():
        match = re.fullmatch(r"(.+) is owned by (\S+) (\S+)", line)
        if not match:
            raise RuntimeError(f"Unexpected package ownership output: {line}")
        filename, owner, version = match.groups()
        record = packages.setdefault(owner, {"package": owner + " " + version,
                                            "dlls": [], "licenses": []})
        record["dlls"].append(filename.rsplit("/", 1)[-1])
    if sum(len(record["dlls"]) for record in packages.values()) != len(dlls):
        raise RuntimeError("Incomplete DLL ownership information")
    for line in run("pacman", "-Ql", *sorted(packages), env=query_env).splitlines():
        owner, name = line.split(" ", 1)
        if "/share/licenses/" not in name:
            continue
        source = msys_root / name.lstrip("/")
        if source.is_file():
            relative = name.split("/share/licenses/", 1)[1]
            destination = stage / "licenses" / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, destination)
            packages[owner]["licenses"].append(destination.relative_to(stage).as_posix())
    for owner, record in packages.items():
        if not record["licenses"]:
            raise RuntimeError(f"No license text found for {owner}; refusing an incomplete package")
        record["licenses"].sort()
    return [packages[owner] for owner in sorted(packages)]


def verify_archive(archive):
    # Use a different working directory and a path containing spaces and Unicode.
    with tempfile.TemporaryDirectory(prefix="Soldier Skirmish 测试 ") as temporary:
        temporary = Path(temporary)
        with zipfile.ZipFile(archive) as source:
            source.extractall(temporary)
        game_dir = temporary / archive.stem
        work = temporary / "working directory"
        work.mkdir()
        env = os.environ.copy()
        system = Path(os.environ["SystemRoot"])
        env["PATH"] = str(system / "System32") + os.pathsep + str(system)
        env["SDL_VIDEODRIVER"] = "dummy"
        env["SDL_AUDIODRIVER"] = "dummy"
        env.pop("SDL_RENDER_DRIVER", None)
        game = game_dir / "soldier-skirmish.exe"
        for args in (("--check-assets",), ("--inspect", "--seed", "42", "--smoke-test"),
                     ("--inspect-yield", "--nav", "theta-frontline", "--seed", "19", "--smoke-test", "--smoke-ticks", "0"),
                     ("--seed", "148", "--attack-arrival-after", "1682", "--inspect-at", "1730", "2",
                      "--smoke-test", "--smoke-ticks", "32"),
                     ("--firing-demo", "--smoke-test", "--smoke-ticks", "30"),
                     ("--combat-demo", "--smoke-test", "--smoke-ticks", "10")):
            print(run(game, *args, cwd=work, env=env, timeout=30))
        for seed in (1, 2, 42):
            print(run(game_dir / "soldier-skirmish-sim.exe", "--seed", seed,
                      "--ticks", 18000, "--require-finished", cwd=work, env=env, timeout=60))
        for scene in ("shared", "swap", "siege-gate", "siege-flank", "clearance", "routes"):
            run(game_dir / "movement-lab.exe", "--scene", scene, "--smoke-ticks", 240,
                cwd=work, env=env, timeout=30)
        run(game_dir / "movement-lab.exe", "--scene", "routes", "--route-mode", "large",
            "--zoom-corner", "--smoke-ticks", 220, cwd=work, env=env, timeout=30)
        run(game_dir / "movement-lab.exe", "--scene", "routes", "--route-mode", "funnel",
            "--smoke-ticks", 330, cwd=work, env=env, timeout=30)
        run(game_dir / "movement-lab.exe", "--scene", "routes", "--route-mode", "rejoin",
            "--smoke-ticks", 500, cwd=work, env=env, timeout=30)
        print("Portable ZIP passed with a system-only PATH and an unrelated working directory.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, default=ROOT / "dist")
    parser.add_argument("--tag", help="Require a release tag matching v<project version>")
    args = parser.parse_args()
    if os.name != "nt":
        raise RuntimeError("Windows packaging must run on Windows")
    compiler = shutil.which("g++")
    if not compiler:
        raise RuntimeError("Run in MSYS2 UCRT64, or use tools/build-windows.ps1")
    prefix = Path(compiler).resolve().parent.parent
    if prefix.name.lower() != "ucrt64" or run("g++", "-dumpmachine") != "x86_64-w64-mingw32":
        raise RuntimeError("Packaging requires the MSYS2 UCRT64 x64 toolchain")
    build = args.build_dir.resolve()
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    if not re.search(r"^CMAKE_BUILD_TYPE:STRING=Release$", cache, re.M):
        raise RuntimeError("Use a Release build for distribution")
    cached_compiler = re.search(r"^CMAKE_CXX_COMPILER:[^=]+=(.+)$", cache, re.M)
    configured = cached_compiler[1].strip() if cached_compiler else ""
    configured = shutil.which(configured) if configured and not Path(configured).is_absolute() else configured
    if not configured or Path(configured).resolve() != Path(compiler).resolve():
        raise RuntimeError("Build compiler differs from the active UCRT64 toolchain")
    version = (build / "VERSION.txt").read_text(encoding="utf-8").strip()
    if args.tag and args.tag != "v" + version:
        raise RuntimeError(f"Tag {args.tag!r} does not match CMake version v{version}")
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    name = f"soldier-skirmish-{version}-windows-x64"
    archive = output / (name + ".zip")
    with tempfile.TemporaryDirectory(prefix="package-", dir=output) as temporary:
        stage = Path(temporary) / name
        print(run("cmake", "--install", build, "--prefix", stage, "--strip"))
        if not (stage / "soldier-skirmish.exe").is_file():
            raise RuntimeError("The build does not contain the SDL game")
        dependencies = collect_licenses(stage, prefix)
        manifest = {
            "version": version, "platform": "windows-x64", "configuration": "Release",
            "commit": run("git", "-C", ROOT, "rev-parse", "HEAD"),
            "dirty": bool(run("git", "-C", ROOT, "status", "--porcelain")),
            "compiler": run("g++", "--version").splitlines()[0],
            "dependencies": dependencies,
        }
        (stage / "BUILD-INFO.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2)
                                                + "\n", encoding="utf-8")
        shutil.copy2(ROOT / "docs/PORTABLE.md", stage / "START-HERE.md")
        hashes = [f"{digest(path)}  {path.relative_to(stage).as_posix()}"
                  for path in sorted(stage.rglob("*")) if path.is_file()]
        (stage / "SHA256SUMS.txt").write_text("\n".join(hashes) + "\n", encoding="utf-8")
        candidate = Path(temporary) / archive.name
        with zipfile.ZipFile(candidate, "w", zipfile.ZIP_DEFLATED) as zipped:
            for path in sorted(stage.rglob("*")):
                if path.is_file():
                    zipped.write(path, name + "/" + path.relative_to(stage).as_posix())
        verify_archive(candidate)
        shutil.copy2(candidate, archive)
    archive.with_suffix(".zip.sha256").write_text(f"{digest(archive)}  {archive.name}\n", encoding="utf-8")
    print(f"Package: {archive} ({archive.stat().st_size:,} bytes)")


if __name__ == "__main__":
    main()
