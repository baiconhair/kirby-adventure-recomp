#!/usr/bin/env python3
"""Unit tests for Kirby's Adventure (USA) Rev 1 (PRG1) support:
- game.toml & game_rev1.toml schema/address integrity
- recomplauncher.json manifest & ROM CRC entries
- kirby-recomp.sh ROM detection/rejection behavior (synthetic files, no ROM required)
- patches/patch_generated.py Rev 1 hooks (bank17 $98E7 continuation + $98FB RTS pop,
  D9Dx shared-body switch wrappers, func_CD24 direct body, bank16 label-based hooks)
"""

import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
import zlib

try:
    import tomllib
except ModuleNotFoundError:  # Python < 3.11 (e.g. Ubuntu 22.04 CI)
    try:
        import tomli as tomllib
    except ModuleNotFoundError:
        tomllib = None

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "patches"))
import patch_generated as pg  # noqa: E402


def _strip_toml_comment(line):
    in_str = False
    escaped = False
    for idx, ch in enumerate(line):
        if escaped:
            escaped = False
            continue
        if in_str:
            if ch == "\\":
                escaped = True
            elif ch == '"':
                in_str = False
        elif ch == '"':
            in_str = True
        elif ch == "#":
            return line[:idx]
    return line


def _toml_bracket_delta(text):
    delta = 0
    in_str = False
    escaped = False
    for ch in text:
        if escaped:
            escaped = False
            continue
        if in_str:
            if ch == "\\":
                escaped = True
            elif ch == '"':
                in_str = False
        elif ch == '"':
            in_str = True
        elif ch == "[":
            delta += 1
        elif ch == "]":
            delta -= 1
    return delta


def _parse_toml_value(raw):
    raw = raw.strip()
    if raw.startswith("["):
        if not raw.endswith("]"):
            raise ValueError(f"Unterminated TOML array: {raw!r}")
        inner = raw[1:-1].strip()
        if not inner:
            return []
        items = []
        buf = []
        depth = 0
        in_str = False
        escaped = False
        for ch in inner:
            if escaped:
                buf.append(ch)
                escaped = False
                continue
            if in_str:
                buf.append(ch)
                if ch == "\\":
                    escaped = True
                elif ch == '"':
                    in_str = False
                continue
            if ch == '"':
                in_str = True
                buf.append(ch)
            elif ch == "[":
                depth += 1
                buf.append(ch)
            elif ch == "]":
                depth -= 1
                buf.append(ch)
            elif ch == "," and depth == 0:
                part = "".join(buf).strip()
                if not part:
                    raise ValueError(f"Empty element in TOML array: {raw!r}")
                items.append(_parse_toml_value(part))
                buf = []
            else:
                buf.append(ch)
        tail = "".join(buf).strip()
        if tail:
            items.append(_parse_toml_value(tail))
        return items
    if raw.startswith('"'):
        val = json.loads(raw)
        if not isinstance(val, str):
            raise ValueError(f"Invalid TOML string: {raw!r}")
        return val
    if raw == "true":
        return True
    if raw == "false":
        return False
    if re.fullmatch(r"[+-]?0x[0-9a-fA-F_]+", raw):
        return int(raw.replace("_", ""), 16)
    if re.fullmatch(r"[+-]?[0-9][0-9_]*", raw):
        return int(raw.replace("_", ""), 10)
    raise ValueError(f"Unsupported TOML value: {raw!r}")


def _parse_toml_fallback(text):
    """Minimal stdlib-only TOML parser for Python < 3.11 (supports game*.toml)."""
    data = {}
    current = data
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        line = _strip_toml_comment(lines[i]).strip()
        i += 1
        if not line:
            continue
        if line.startswith("[[") and line.endswith("]]"):
            keys = [k.strip() for k in line[2:-2].split(".")]
            if not all(re.fullmatch(r"[A-Za-z0-9_-]+", k) for k in keys):
                raise ValueError(f"Invalid TOML table array header: {line!r}")
            node = data
            for k in keys[:-1]:
                node = node.setdefault(k, {})
            arr = node.setdefault(keys[-1], [])
            if not isinstance(arr, list):
                raise ValueError(f"TOML key {keys[-1]!r} is not an array of tables")
            entry = {}
            arr.append(entry)
            current = entry
            continue
        if line.startswith("[") and line.endswith("]"):
            keys = [k.strip() for k in line[1:-1].split(".")]
            if not all(re.fullmatch(r"[A-Za-z0-9_-]+", k) for k in keys):
                raise ValueError(f"Invalid TOML table header: {line!r}")
            node = data
            for k in keys:
                node = node.setdefault(k, {})
                if not isinstance(node, dict):
                    raise ValueError(f"TOML key {k!r} is not a table")
            current = node
            continue
        if "=" not in line:
            raise ValueError(f"Invalid TOML line: {line!r}")
        key, val = line.split("=", 1)
        key = key.strip()
        val = val.strip()
        if not re.fullmatch(r"[A-Za-z0-9_-]+", key):
            raise ValueError(f"Invalid TOML key: {key!r}")
        if key in current:
            raise ValueError(f"Duplicate TOML key: {key!r}")
        if val.startswith("["):
            balance = _toml_bracket_delta(val)
            parts = [val]
            while balance > 0:
                if i >= len(lines):
                    raise ValueError(f"Unterminated TOML array for key {key!r}")
                nxt = _strip_toml_comment(lines[i]).strip()
                i += 1
                if nxt:
                    parts.append(nxt)
                    balance += _toml_bracket_delta(nxt)
            val = " ".join(parts)
        current[key] = _parse_toml_value(val)
    return data


def _load_toml(path):
    if tomllib is not None:
        with open(path, "rb") as fp:
            return tomllib.load(fp)
    with open(path, "r", encoding="utf-8") as fp:
        return _parse_toml_fallback(fp.read())


class TestRev1ConfigAndManifest(unittest.TestCase):
    def test_toml_files_valid_and_consistent(self):
        prg0 = _load_toml(os.path.join(ROOT, "game.toml"))
        rev1 = _load_toml(os.path.join(ROOT, "game_rev1.toml"))

        self.assertEqual(prg0["game"]["output_prefix"], "kirby")
        self.assertEqual(rev1["game"]["output_prefix"], "kirby")
        self.assertEqual(prg0["mapper"]["bank_switch"], rev1["mapper"]["bank_switch"])
        self.assertEqual(prg0["trampoline"], rev1["trampoline"])
        self.assertEqual(prg0["absorb_jsr_ret"], rev1["absorb_jsr_ret"])

        # Rev 1 bank 17 has all 5 indirect continuations pointing to $98F0
        conts = rev1["indirect_continuation"]
        self.assertEqual(len(conts), 5)
        self.assertEqual(
            sorted(c["jmp_addr"] for c in conts),
            [0x979C, 0x97DB, 0x986C, 0x98C9, 0x98E7],
        )
        for c in conts:
            self.assertEqual(c["bank"], 17)
            self.assertEqual(c["continuation"], 0x98F0)

        # Fixed bank list is identical; bank21/bank30/bank17 have Rev 1 shifted addresses
        self.assertEqual(prg0["functions"]["fixed"], rev1["functions"]["fixed"])
        self.assertIn(0x9766, rev1["functions"]["bank17"])
        self.assertIn(0x9C59, rev1["functions"]["bank17"])
        self.assertIn(0xB065, rev1["functions"]["bank21"])
        self.assertIn(0xA251, rev1["functions"]["bank21"])
        self.assertIn(0xA3FC, rev1["functions"]["bank30"])

    def test_recomplauncher_manifest_has_prg0_and_rev1(self):
        with open(os.path.join(ROOT, "recomplauncher.json"), "r", encoding="utf-8") as fp:
            cfg = json.load(fp)
        roms = cfg["inputs"][0]["dumps"]
        by_crc = {r["crc32"].lower(): r for r in roms}
        self.assertIn("4f20b058", by_crc)
        self.assertIn("c68f0885", by_crc)
        self.assertEqual(by_crc["4f20b058"]["size"], 786448)
        self.assertEqual(by_crc["c68f0885"]["size"], 786448)
        self.assertIn("c68f0885", cfg["exit_codes"]["4"].lower())
        self.assertIn("4f20b058", cfg["exit_codes"]["4"].lower())

    def test_kirby_recomp_sh_rejects_bad_roms_and_mentions_rev1(self):
        script = os.path.join(ROOT, "kirby-recomp.sh")
        with tempfile.TemporaryDirectory() as tmp:
            bad_rom = os.path.join(tmp, "bad.nes")
            with open(bad_rom, "wb") as fp:
                fp.write(b"NES\x1a" + b"\x00" * (786448 - 4))
            proc = subprocess.run(
                [script, "--prepare", "--game", bad_rom, "--data", os.path.join(tmp, "data")],
                capture_output=True,
                text=True,
            )
            self.assertEqual(proc.returncode, 4, proc.stderr)
            self.assertIn("4f20b058", proc.stderr.lower())
            self.assertIn("c68f0885", proc.stderr.lower())


class TestRev1PatcherHooks(unittest.TestCase):
    def test_patch_rev1_bank17_continuation_applies_and_pops_rts(self):
        sample = (
            "void func_98D2_b17(void) {\n"
            "#ifdef RECOMP_STACK_TRACKING\n"
            '    recomp_stack_push("func_98D2_b17");\n'
            "#endif\n"
            "label_98E7:;\n"
            "    /* $98E7: 6C */ nes_instruction_boundary(0x98E7, 5); { "
            "uint16_t _jt = nes_read16_jmpbug(0x6038); "
            "nes_cpu_instruction_boundary(_jt, 2); "
            "call_by_address_tail(_jt, -1); return; }\n"
            "}\n"
        )
        stats = {"rev1_b17_98e7_applied": 0}
        patched = pg.patch_rev1_bank17_continuation(sample, stats)
        self.assertEqual(stats["rev1_b17_98e7_applied"], 1)
        self.assertIn("nes_dispatch_indirect_continuation(_jt, 17, 0x98EF)", patched)
        self.assertIn("g_rts_target", patched)
        self.assertIn("g_cpu.S++", patched)
        self.assertIn("recomp_stack_pop();", patched)
        self.assertNotIn("call_by_address_tail", patched)

        # Idempotency check
        stats2 = {"rev1_b17_98e7_applied": 0}
        patched2 = pg.patch_rev1_bank17_continuation(patched, stats2)
        self.assertEqual(stats2["rev1_b17_98e7_applied"], 0)
        self.assertEqual(patched2, patched)

        # Upgrades legacy WIP patch that lacked $98FB RTS pop
        legacy = (
            "void func_98D2_b17(void) {\n"
            "label_98E7:;\n"
            "    /* $98E7: 6C */ nes_instruction_boundary(0x98E7, 5); { "
            "uint16_t _jt = nes_read16_jmpbug(0x6038); "
            "nes_cpu_instruction_boundary(_jt, 2); "
            "if (nes_dispatch_indirect_continuation(_jt, 17, 0x98EF)) { "
            "g_cpu.X = nes_read(0x0A); "
            "nes_write(0x00, nes_read((0x98FC + g_cpu.X) & 0xFFFF)); "
            "} return; }\n"
            "}\n"
        )
        stats3 = {"rev1_b17_98e7_applied": 0}
        upgraded = pg.patch_rev1_bank17_continuation(legacy, stats3)
        self.assertEqual(stats3["rev1_b17_98e7_applied"], 1)
        self.assertIn("g_rts_target", upgraded)

    def test_patch_wide_actors_d9dx_shared_body_wrapper(self):
        sample = (
            "static void func_CB9F_body(int _entry) {\n"
            "    switch (_entry) {\n"
            "    case 363: goto label_D9D0;\n"
            "    }\n"
            "label_D9D0:;\n"
            "    return;\n"
            "}\n"
            "void func_D9D0(void) {\n"
            "#ifdef RECOMP_STACK_TRACKING\n"
            '    recomp_stack_push("func_D9D0");\n'
            "#endif\n"
            "    func_CB9F_body(363);\n"
            "}\n"
        )
        stats = {k: 0 for k in (
            "metasprites_applied", "tail_gotos_applied", "cull_d9c8_applied",
            "cull_d9dx_applied", "b17_85c5_applied", "b17_a0ad_applied",
            "b28_8162_applied", "stream_applied", "room_init_removed",
            "room_init_applied", "room_load_applied", "e9bb_applied", "ea56_applied",
        )}
        patched = pg.patch_wide_actors_file(sample, stats)
        self.assertEqual(stats["cull_d9dx_applied"], 1)
        self.assertIn("kirby_wide_actors_get_cull_bounds(g_cpu.X, &_wa_min_x, &_wa_max_x)", patched)
        # Idempotent
        stats2 = dict.fromkeys(stats, 0)
        patched2 = pg.patch_wide_actors_file(patched, stats2)
        self.assertEqual(stats2["cull_d9dx_applied"], 0)
        self.assertEqual(patched2, patched)

    def test_patch_jump_assist_rev1_direct_cd24_and_bank16_labels(self):
        b31_sample = (
            "void func_CD24(void) {\n"
            "#ifdef RECOMP_STACK_TRACKING\n"
            '    recomp_stack_push("func_CD24");\n'
            "#endif\n"
            "label_CD24:;\n"
            "label_CD7E:;\n"
            "label_CD91:;\n"
            "    /* $CD91: A6 */ nes_instruction_boundary(0xCD91, 3); g_cpu.X = nes_read(0x6E); FLAG_NZ(g_cpu.X);\n"
            "}\n"
        )
        stats = {k: 0 for k in (
            "ja_acee_applied", "ja_aae8_applied", "ja_ab06_applied",
            "ja_a88f_applied", "ja_a9f9_applied", "ja_cce5_applied", "ja_cd91_applied",
        )}
        patched = pg.patch_jump_assist_file(b31_sample, stats)
        self.assertEqual(stats["ja_cd91_applied"], 1)
        self.assertIn("int _ja_post_script_ran = 0;", patched)
        self.assertIn("kirby_jump_assist_post_script()", patched)
        # Idempotent
        stats2 = dict.fromkeys(stats, 0)
        patched2 = pg.patch_jump_assist_file(patched, stats2)
        self.assertEqual(stats2["ja_cd91_applied"], 0)
        self.assertEqual(patched2, patched)

    def test_patch_rom_stability_bank20_prg0_and_rev1(self):
        # USA PRG0 ($8FA0 -> label_8FC5), with unrelated $9A43 NOP
        prg0_sample = (
            "void func_8F78_b20(void) {\n"
            "label_8FA0:;\n"
            "    /* $8FA0: B0 */ nes_instruction_boundary(0x8FA0, 2); if (g_cpu.C) { maybe_trigger_vblank(1); goto label_8FC5; }\n"
            "label_8FA2:;\n"
            "label_8FC5:;\n"
            "}\n"
            "label_9A43:;\n"
            "    /* $9A43: 80 */ nes_instruction_boundary(0x9A43, 2); /* NOP */\n"
        )
        self.assertFalse(pg._verify_bank20_unbalanced_stack_fixed(prg0_sample))
        stats = {"rom_8fa0_applied": 0, "rom_a03a_applied": 0}
        prg0_patched = pg.patch_rom_stability_file(prg0_sample, stats)
        self.assertEqual(stats["rom_8fa0_applied"], 1)
        self.assertIn("if (g_cpu.C) { g_cpu.S++; maybe_trigger_vblank(1); goto label_8FC5; }", prg0_patched)
        self.assertIn("/* $9A43: 80 */ nes_instruction_boundary(0x9A43, 2); /* NOP */", prg0_patched)
        self.assertTrue(pg._verify_bank20_unbalanced_stack_fixed(prg0_patched))
        # Idempotent
        stats_idem = {"rom_8fa0_applied": 0, "rom_a03a_applied": 0}
        self.assertEqual(pg.patch_rom_stability_file(prg0_patched, stats_idem), prg0_patched)
        self.assertEqual(stats_idem["rom_8fa0_applied"], 0)

        # USA Rev 1 ($9A43 -> label_9A68), with unrelated $8FA0
        rev1_sample = (
            "void func_9A1B_b20(void) {\n"
            "label_9A43:;\n"
            "    /* $9A43: B0 */ nes_instruction_boundary(0x9A43, 2); if (g_cpu.C) { maybe_trigger_vblank(1); goto label_9A68; }\n"
            "label_9A45:;\n"
            "label_9A68:;\n"
            "}\n"
            "label_8FA0:;\n"
            "    /* $8FA0: B9 */ nes_instruction_boundary(0x8FA0, 4); g_cpu.A = nes_read((0x6236 + g_cpu.Y) & 0xFFFF);\n"
        )
        self.assertFalse(pg._verify_bank20_unbalanced_stack_fixed(rev1_sample))
        stats_r1 = {"rom_8fa0_applied": 0, "rom_a03a_applied": 0}
        rev1_patched = pg.patch_rom_stability_file(rev1_sample, stats_r1)
        self.assertEqual(stats_r1["rom_8fa0_applied"], 1)
        self.assertIn("if (g_cpu.C) { g_cpu.S++; maybe_trigger_vblank(1); goto label_9A68; }", rev1_patched)
        self.assertIn("/* $8FA0: B9 */", rev1_patched)
        self.assertTrue(pg._verify_bank20_unbalanced_stack_fixed(rev1_patched))
        # Idempotent
        stats_r1_idem = {"rom_8fa0_applied": 0, "rom_a03a_applied": 0}
        self.assertEqual(pg.patch_rom_stability_file(rev1_patched, stats_r1_idem), rev1_patched)
        self.assertEqual(stats_r1_idem["rom_8fa0_applied"], 0)

        # Rejects partially patched output (one patched + one unpatched)
        self.assertFalse(pg._verify_bank20_unbalanced_stack_fixed(rev1_patched + "\n" + rev1_sample))


if __name__ == "__main__":
    unittest.main(verbosity=2)
