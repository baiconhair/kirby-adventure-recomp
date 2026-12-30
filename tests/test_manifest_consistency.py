#!/usr/bin/env python3
"""Standalone consistency test for recomplauncher.json, config.c, extras.c,
keybinds.ini, README.md, and patches/patch_generated.py.

Pure Python 3 stdlib; requires no ROM and writes no repository artifacts.
"""

import json
import pathlib
import py_compile
import re
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent

FAILURES = []
CHECKS_RUN = 0


def check(cond: bool, msg: str) -> None:
    global CHECKS_RUN
    CHECKS_RUN += 1
    if not cond:
        FAILURES.append(msg)
        print(f"FAIL: {msg}", file=sys.stderr)


def read_text(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8")


def parse_config_c(text: str):
    """Extract (loaded_keys, section_to_keys, clamp_bounds) from nesrecomp/runner/src/config.c."""
    load_match = re.search(
        r"void\s+config_load\s*\([^)]*\)\s*\{(?P<body>.*?)^\}",
        text,
        re.MULTILINE | re.DOTALL,
    )
    check(load_match is not None, "config_load() found in nesrecomp/runner/src/config.c")
    load_body = load_match.group("body") if load_match else ""

    loaded_keys = set(re.findall(r'str(?:case)?cmp\s*\(\s*key\s*,\s*"([^"]+)"\s*\)', load_body))
    # Dynamic Player<1..4>Device support
    for i in range(1, 5):
        loaded_keys.add(f"Player{i}Device")

    # Extract key -> (lo, hi) from clampi(val, lo, hi) / clampi((int)v, lo, hi)
    clamp_bounds = {}
    for m in re.finditer(
        r'str(?:case)?cmp\s*\(\s*key\s*,\s*"([^"]+)"\s*\)[^;\n]*(?:\n[^\n]*){0,4}?clampi\s*\([^,]+,\s*(-?\d+)\s*,\s*(-?\d+)\s*\)',
        load_body,
    ):
        clamp_bounds[m.group(1)] = (int(m.group(2)), int(m.group(3)))
    # parse_frames_val clamps [0, 15]
    for m in re.finditer(r'str(?:case)?cmp\s*\(\s*key\s*,\s*"([^"]+)"\s*\)[^\n]*\n[^\n]*parse_frames_val', load_body):
        clamp_bounds[m.group(1)] = (0, 15)

    # Extract written [Section] -> set(Key) from config_write_struct()
    write_match = re.search(
        r"static\s+(?:void|int)\s+config_write_struct\s*\([^)]*\)\s*\{(?P<body>.*?)^\}",
        text,
        re.MULTILINE | re.DOTALL,
    )
    check(write_match is not None, "config_write_struct() found in nesrecomp/runner/src/config.c")
    write_body = write_match.group("body") if write_match else ""

    section_keys = {}
    cur_section = None
    for m in re.finditer(r'fprintf\s*\(\s*f\s*,\s*"([^"]+)"', write_body):
        fmt = m.group(1)
        sec_m = re.match(r"\[([^\]]+)\]", fmt)
        if sec_m:
            cur_section = sec_m.group(1)
            section_keys.setdefault(cur_section, set())
            continue
        if cur_section:
            for km in re.finditer(r"([A-Za-z0-9_%]+)\s*=", fmt):
                kname = km.group(1)
                if "%d" in kname:
                    for p in range(1, 5):
                        section_keys[cur_section].add(kname.replace("%d", str(p)))
                else:
                    section_keys[cur_section].add(kname)

    return loaded_keys, section_keys, clamp_bounds


def parse_extras_c(text: str):
    """Extract CLI flags, usage flags, env vars, and hotkey defs from extras.c."""
    # CLI flags in game_handle_arg()
    arg_match = re.search(
        r"int\s+game_handle_arg\s*\([^)]*\)\s*\{(?P<body>.*?)^\}",
        text,
        re.MULTILINE | re.DOTALL,
    )
    check(arg_match is not None, "game_handle_arg() found in extras.c")
    arg_body = arg_match.group("body") if arg_match else ""

    cli_flags = set()
    for m in re.finditer(r'strn?cmp\s*\(\s*key\s*,\s*"(--[a-z0-9-]+)=?"', arg_body):
        cli_flags.add(m.group(1))

    # CLI flags listed in game_arg_usage()
    usage_match = re.search(
        r"const\s+char\s*\*\s*game_arg_usage\s*\(\s*void\s*\)\s*\{(?P<body>.*?)^\}",
        text,
        re.MULTILINE | re.DOTALL,
    )
    check(usage_match is not None, "game_arg_usage() found in extras.c")
    usage_body = usage_match.group("body") if usage_match else ""
    usage_flags = set(re.findall(r"--[a-z0-9-]+", usage_body))

    # Env vars read in game_on_init()
    init_match = re.search(
        r"void\s+game_on_init\s*\(\s*void\s*\)\s*\{(?P<body>.*?)^\}",
        text,
        re.MULTILINE | re.DOTALL,
    )
    check(init_match is not None, "game_on_init() found in extras.c")
    init_body = init_match.group("body") if init_match else ""
    init_env_vars = set(re.findall(r'getenv\s*\(\s*"(NESRECOMP_[A-Z0-9_]+)"\s*\)', init_body))

    # Hotkey definitions in s_kirby_hotkeys[]
    hk_match = re.search(
        r"s_kirby_hotkeys\s*\[[^\]]*\]\s*=\s*\{(?P<body>.*?)\};",
        text,
        re.DOTALL,
    )
    check(hk_match is not None, "s_kirby_hotkeys[] found in extras.c")
    hk_body = hk_match.group("body") if hk_match else ""
    hotkeys = {}
    for m in re.finditer(
        r'\{\s*"([^"]+)"\s*,\s*"[^"]*"\s*,\s*SDL_SCANCODE_([A-Z0-9_]+)\s*,',
        hk_body,
    ):
        hotkeys[m.group(1)] = m.group(2)

    return cli_flags, usage_flags, init_env_vars, hotkeys


def parse_ini_sections(text: str):
    """Parse an INI file preserving duplicate detection per section."""
    sections = {}
    duplicates = []
    cur = None
    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or line.startswith(";"):
            continue
        if line.startswith("[") and line.endswith("]"):
            cur = line[1:-1].strip()
            sections.setdefault(cur, {})
            continue
        if "=" in line and cur is not None:
            k, v = line.split("=", 1)
            k = k.strip()
            v = v.strip()
            if k in sections[cur]:
                duplicates.append((cur, k))
            sections[cur][k] = v
    return sections, duplicates


def test_manifest_and_config_consistency():
    manifest = json.loads(read_text("recomplauncher.json"))
    config_text = read_text("nesrecomp/runner/src/config.c")
    pillarbox_text = read_text("nesrecomp/runner/src/pillarbox_border.c")
    sh_text = read_text("kirby-recomp.sh")
    ps1_text = read_text("kirby-recomp.ps1")

    loaded_keys, section_keys, clamp_bounds = parse_config_c(config_text)

    # Top-level structure
    check(manifest.get("format") == 1, "recomplauncher.json format == 1")
    check(bool(manifest.get("name")) and bool(manifest.get("repo")), "recomplauncher.json has name and repo")
    for code in ("0", "2", "3", "4"):
        check(code in manifest.get("exit_codes", {}), f"recomplauncher.json exit_codes contains '{code}'")

    # Prepare & start scripts exist and CRC matches shell/PowerShell scripts
    prep_prog = manifest.get("prepare", {}).get("program", [])
    start_prog = manifest.get("start", {}).get("program", [])
    check(bool(prep_prog) and (ROOT / prep_prog[0]).is_file(), f"prepare.program exists: {prep_prog}")
    check(bool(start_prog) and (ROOT / start_prog[0]).is_file(), f"start.program exists: {start_prog}")

    dumps = manifest.get("inputs", [{}])[0].get("dumps", [])
    check(len(dumps) >= 1, "recomplauncher.json defines at least one ROM dump")
    for dump in dumps:
        crc = dump.get("crc32", "").lower()
        check(re.fullmatch(r"[0-9a-f]{8}", crc) is not None, f"valid 8-hex CRC32 in manifest: {crc}")
        check(crc in sh_text.lower(), f"manifest CRC32 {crc} referenced in kirby-recomp.sh")
        check(crc in ps1_text.lower(), f"manifest CRC32 {crc} referenced in kirby-recomp.ps1")

    # Prepare options flags handled in kirby-recomp.ps1
    for opt in manifest.get("prepare", {}).get("options", []):
        for arg in opt.get("args", []):
            check(arg in ps1_text, f"prepare.option arg '{arg}' handled in kirby-recomp.ps1")

    # Config always keys exist in config.c
    for cfg in manifest.get("config", []):
        for full_key in cfg.get("always", {}):
            check("/" in full_key, f"config.always key '{full_key}' uses Section/Key format")
            sec, key = full_key.split("/", 1)
            check(key in loaded_keys, f"config.always key '{full_key}' parsed by config_load()")
            check(
                sec in section_keys and key in section_keys[sec],
                f"config.always key '{full_key}' written under [{sec}] in config_write_struct()",
            )

    # Known string-enum parsers
    pillarbox_names = set(re.findall(r'streq_ci_local\s*\([^,]+,\s*"([^"]+)"\s*\)', pillarbox_text))
    pillarbox_names.update({"0", "1", "2", "3"})
    known_enums = {
        "Palette": {"raw", "2c02", "fbx", "0", "1", "2"},
        "PillarboxBorder": pillarbox_names,
        "MarginStyle": {"off", "fade", "border", "mist", "raw", "0", "1", "2", "3", "4"},
        "AbilityColors": {"off", "none", "vanilla", "nes", "rgb", "expanded", "0", "1", "2"},
        "HoverButton": {"up", "off", "nes", "both", "a+up", "up+a", "jump", "a", "a-only", "jump-only", "0", "1", "2"},
    }

    settings = manifest.get("settings", [])
    check(len(settings) > 0, "recomplauncher.json defines settings")
    seen_ids = set()
    declared_values = {}

    for s in settings:
        sid = s.get("id", "")
        check(bool(sid) and sid not in seen_ids, f"unique non-empty setting id '{sid}'")
        seen_ids.add(sid)

        defaults = s.get("defaults", {})
        choices = s.get("choices")
        slider = s.get("slider")
        check(bool(defaults), f"setting '{sid}' defines defaults")
        check((choices is not None) ^ (slider is not None), f"setting '{sid}' defines either choices or slider")

        all_key_vals = []
        for k, v in defaults.items():
            all_key_vals.append((k, str(v), "default"))

        if choices is not None:
            check(len(choices) >= 2, f"setting '{sid}' has at least 2 choices")
            choice_combos = []
            for ch in choices:
                cset = ch.get("set", {})
                check(set(cset.keys()) == set(defaults.keys()), f"setting '{sid}' choice keys match defaults keys")
                choice_combos.append({k: str(v) for k, v in cset.items()})
                for k, v in cset.items():
                    all_key_vals.append((k, str(v), f"choice '{ch.get('label', '')}'"))
                    declared_values.setdefault(k, set()).add(str(v))
            check(
                {k: str(v) for k, v in defaults.items()} in choice_combos,
                f"setting '{sid}' defaults match one of its choices",
            )

        if slider is not None:
            skey = slider.get("key", "")
            smin = slider.get("min")
            smax = slider.get("max")
            sstep = slider.get("step", 1)
            check(skey in defaults, f"slider setting '{sid}' key '{skey}' present in defaults")
            check(isinstance(smin, int) and isinstance(smax, int) and smin < smax and sstep > 0,
                  f"slider setting '{sid}' has valid min/max/step")
            dval = int(defaults[skey])
            check(smin <= dval <= smax, f"slider setting '{sid}' default {dval} in [{smin}, {smax}]")
            _, bare_key = skey.split("/", 1)
            if bare_key in clamp_bounds:
                lo, hi = clamp_bounds[bare_key]
                check(lo <= smin and smax <= hi,
                      f"slider setting '{sid}' range [{smin},{smax}] within config.c clamp [{lo},{hi}]")
            declared_values.setdefault(skey, set()).add(str(dval))

        for full_key, val_str, origin in all_key_vals:
            check("/" in full_key, f"setting '{sid}' {origin} key '{full_key}' uses Section/Key")
            sec, key = full_key.split("/", 1)
            check(key in loaded_keys, f"setting '{sid}' {origin} key '{full_key}' parsed by config_load()")
            check(
                sec in section_keys and key in section_keys[sec],
                f"setting '{sid}' {origin} key '{full_key}' written under [{sec}] in config_write_struct()",
            )
            if key in known_enums:
                check(val_str.lower() in known_enums[key],
                      f"setting '{sid}' {origin} value '{val_str}' valid for {key}")
            elif key in clamp_bounds:
                ival = int(val_str)
                lo, hi = clamp_bounds[key]
                check(lo <= ival <= hi,
                      f"setting '{sid}' {origin} value {ival} within config.c clamp [{lo},{hi}] for {key}")

    # Validate all `when` conditions refer to declared keys & values
    for s in settings:
        sid = s.get("id", "")
        for full_key, val in s.get("when", {}).items():
            check(full_key in declared_values, f"setting '{sid}' when-key '{full_key}' declared by another setting")
            if full_key in declared_values:
                check(str(val) in declared_values[full_key],
                      f"setting '{sid}' when-value '{full_key}={val}' matches a valid choice")

    return manifest


def test_cli_env_and_readme_consistency(manifest):
    extras_text = read_text("extras.c")
    readme_text = read_text("README.md")
    cli_flags, usage_flags, init_env_vars, extras_hotkeys = parse_extras_c(extras_text)

    # 1. Every primary CLI flag handled in game_handle_arg() is documented in game_arg_usage()
    # (negated --no-* flags and legacy aliases are exempt if their primary flag is listed)
    alias_to_primary = {
        "--reflections": "--water-reflections",
        "--water-transparency": "--underwater-translucency",
    }
    for flag in sorted(cli_flags):
        if flag.startswith("--no-"):
            continue
        target = alias_to_primary.get(flag, flag)
        check(target in usage_flags, f"CLI flag '{flag}' in game_handle_arg() documented in game_arg_usage()")

    # 2. Every CLI flag documented in README.md's Enhancements/CLI table exists in extras.c or runner
    runner_src_text = "\n".join(
        p.read_text(encoding="utf-8", errors="ignore")
        for p in (ROOT / "nesrecomp/runner/src").rglob("*.c")
    )
    runner_flags = set(re.findall(r'strn?cmp\s*\([^,]+,\s*"(--[a-z0-9-]+)=?"', runner_src_text))
    all_code_flags = cli_flags | runner_flags

    readme_cli_section = readme_text.split("## Enhancements, CLI Flags & `config.ini`", 1)[-1]
    readme_cli_section = readme_cli_section.split("## Technical & Developer Guide", 1)[0]
    for flag in sorted(set(re.findall(r"`(--[a-z0-9-]+)", readme_cli_section))):
        check(flag in all_code_flags, f"README CLI flag '{flag}' implemented in extras.c or runner")

    # 3. Every NESRECOMP_* env var documented in README.md is read in extras.c or nesrecomp/runner/src/
    all_env_vars = init_env_vars | set(re.findall(r'getenv\s*\(\s*"(NESRECOMP_[A-Z0-9_]+)"\s*\)', runner_src_text))
    readme_env_vars = set(re.findall(r"`(NESRECOMP_[A-Z0-9_]+)`", readme_cli_section))
    check(len(readme_env_vars) > 0, "README.md documents NESRECOMP_* environment variables")
    for ev in sorted(readme_env_vars):
        check(ev in all_env_vars, f"README env var '{ev}' is read via getenv() in codebase")
    for ev in sorted(init_env_vars):
        check(ev in readme_env_vars, f"extras.c game_on_init() env var '{ev}' documented in README.md")

    # 4. README.md setting count matches recomplauncher.json
    count_m = re.search(r"all\s+(\d+)\s+game\s+settings", readme_text)
    check(count_m is not None, "README.md mentions RecompLauncher game settings count")
    if count_m:
        check(
            int(count_m.group(1)) == len(manifest["settings"]),
            f"README.md setting count ({count_m.group(1)}) == recomplauncher.json ({len(manifest['settings'])})",
        )

    return extras_hotkeys


def test_keybinds_consistency(extras_hotkeys):
    keybinds_text = read_text("keybinds.ini")
    keybinds_c_text = read_text("nesrecomp/runner/src/keybinds.c")
    readme_text = read_text("README.md")

    sections, duplicates = parse_ini_sections(keybinds_text)
    check(not duplicates, f"keybinds.ini has no duplicate keys: {duplicates}")

    for required_sec in ("player1", "camera", "zapper", "gamepad1", "gamepad2", "hotkeys"):
        check(required_sec in sections, f"keybinds.ini contains [{required_sec}] section")

    # Player & gamepad button keys match keybinds.c s_buttons[]
    expected_buttons = {"a", "b", "select", "start", "up", "down", "left", "right"}
    for b in expected_buttons:
        check(b in sections.get("player1", {}), f"keybinds.ini [player1] has button '{b}'")
        check(b in sections.get("gamepad1", {}), f"keybinds.ini [gamepad1] has button '{b}'")
        check(b in sections.get("gamepad2", {}), f"keybinds.ini [gamepad2] has button '{b}'")
        check(f'"{b}"' in keybinds_c_text, f"keybinds.c defines button '{b}'")

    # Camera actions match keybinds.c s_camera_buttons[]
    cam_keys = set(re.findall(r'\{\s*"([a-z_]+)"\s*,\s*NES_CAMERA_', keybinds_c_text))
    check(cam_keys == set(sections.get("camera", {}).keys()),
          f"keybinds.ini [camera] keys match keybinds.c ({sorted(cam_keys)})")

    # [hotkeys] match extras.c s_kirby_hotkeys[] (names AND default keys)
    ini_hotkeys = sections.get("hotkeys", {})
    check(
        set(ini_hotkeys.keys()) == set(extras_hotkeys.keys()),
        f"keybinds.ini [hotkeys] keys {sorted(ini_hotkeys.keys())} == extras.c {sorted(extras_hotkeys.keys())}",
    )
    for hk, sc in extras_hotkeys.items():
        if hk in ini_hotkeys:
            check(
                ini_hotkeys[hk].upper() == sc.upper(),
                f"keybinds.ini [hotkeys] '{hk}' default '{ini_hotkeys[hk]}' == extras.c SDL_SCANCODE_{sc}",
            )

    # README Quick Enhancement Hotkeys table matches [hotkeys]
    hk_sec_m = re.search(
        r"### Quick Enhancement Hotkeys.*?(?=\n###|\n##|\Z)",
        readme_text,
        re.DOTALL,
    )
    check(hk_sec_m is not None, "README.md has Quick Enhancement Hotkeys table")
    if hk_sec_m:
        readme_hotkeys = {}
        for m in re.finditer(r"\|\s*`([^`]+)`\s*\|\s*`([a-z0-9_]+)`\s*\|", hk_sec_m.group(0)):
            readme_hotkeys[m.group(2)] = m.group(1)
        check(
            readme_hotkeys == ini_hotkeys,
            f"README.md hotkeys table {readme_hotkeys} == keybinds.ini {ini_hotkeys}",
        )


def test_patch_generated_py_compile():
    patch_script = ROOT / "patches" / "patch_generated.py"
    check(patch_script.is_file(), "patches/patch_generated.py exists")
    with tempfile.TemporaryDirectory() as tmpdir:
        cfile = pathlib.Path(tmpdir) / "patch_generated.pyc"
        try:
            py_compile.compile(str(patch_script), cfile=str(cfile), doraise=True)
            check(cfile.is_file(), "patches/patch_generated.py compiled cleanly via py_compile")
        except py_compile.PyCompileError as exc:
            check(False, f"patches/patch_generated.py failed py_compile: {exc}")


def main() -> int:
    manifest = test_manifest_and_config_consistency()
    extras_hotkeys = test_cli_env_and_readme_consistency(manifest)
    test_keybinds_consistency(extras_hotkeys)
    test_patch_generated_py_compile()

    if FAILURES:
        print(f"test_manifest_consistency: {len(FAILURES)} failure(s) out of {CHECKS_RUN} checks", file=sys.stderr)
        return 1
    print(f"PASS: test_manifest_consistency ({CHECKS_RUN} checks passed)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
