#!/usr/bin/env python3
"""Unit tests for launcher entrypoints (kirby-recomp.sh, kirby-recomp.ps1, recomplauncher.json).

No ROM or compiled game binary is required.
"""

import json
import os
import shutil
import stat
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SH_SCRIPT = os.path.join(ROOT, "kirby-recomp.sh")
PS1_SCRIPT = os.path.join(ROOT, "kirby-recomp.ps1")
MANIFEST = os.path.join(ROOT, "recomplauncher.json")


class TestKirbyRecompShArgs(unittest.TestCase):
    def _run_sh(self, args, env=None):
        run_env = os.environ.copy()
        if env:
            run_env.update(env)
        return subprocess.run(
            [SH_SCRIPT, *args],
            capture_output=True,
            text=True,
            env=run_env,
        )

    def test_help_flags_exit_zero_without_creating_data_dir(self):
        for flag in ("--help", "-h"):
            with self.subTest(flag=flag), tempfile.TemporaryDirectory() as tmp:
                data_dir = os.path.join(tmp, "should_not_exist")
                proc = self._run_sh([flag], env={"RECOMPLAUNCHER_DATA": data_dir})
                self.assertEqual(proc.returncode, 0, proc.stderr)
                self.assertIn("Usage:", proc.stdout)
                for opt in ("--prepare", "--game", "--data", "--help"):
                    self.assertIn(opt, proc.stdout)
                self.assertFalse(os.path.exists(data_dir), f"{flag} must not create DATA_DIR")

    def test_prepare_help_exits_zero_without_creating_data_dir(self):
        with tempfile.TemporaryDirectory() as tmp:
            data_dir = os.path.join(tmp, "should_not_exist")
            proc = self._run_sh(["--prepare", "--help", "--data", data_dir])
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn("Usage:", proc.stdout)
            self.assertFalse(os.path.exists(data_dir))

    def test_prepare_rejects_single_and_multiple_unknown_flags(self):
        cases = [
            (["--prepare", "--bogus", "--data", "{data}"], ["--bogus"]),
            (["--data", "{data}", "--prepare", "--foo", "--bar=1"], ["--foo", "--bar=1"]),
            (["--prepare", "--data", "{data}", "extra arg", ""], ["'extra arg'", '""']),
        ]
        for raw_args, expected_tokens in cases:
            with self.subTest(args=raw_args), tempfile.TemporaryDirectory() as tmp:
                data_dir = os.path.join(tmp, "data dir")
                args = [data_dir if a == "{data}" else a for a in raw_args]
                proc = self._run_sh(args)
                self.assertEqual(proc.returncode, 1, proc.stderr)
                self.assertNotIn("progress ", proc.stdout)
                self.assertIn("Error: unrecognized argument(s) for --prepare:", proc.stderr)
                self.assertIn("Valid --prepare options:", proc.stderr)
                self.assertNotIn("Windows-only", proc.stderr)

                log_path = os.path.join(data_dir, "prepare.log")
                self.assertTrue(os.path.isfile(log_path))
                with open(log_path, "r", encoding="utf-8") as fp:
                    log_text = fp.read()
                self.assertIn("Error: unrecognized argument(s) for --prepare:", log_text)
                self.assertIn("Valid --prepare options:", log_text)
                for tok in expected_tokens:
                    self.assertIn(tok, proc.stderr)
                    self.assertIn(tok, log_text)

    def test_prepare_rejects_windows_only_flags_with_note(self):
        for flag in ("--install-w64devkit", "--install-python"):
            with self.subTest(flag=flag), tempfile.TemporaryDirectory() as tmp:
                data_dir = os.path.join(tmp, "data")
                proc = self._run_sh(["--prepare", flag, "--data", data_dir])
                self.assertEqual(proc.returncode, 1, proc.stderr)
                self.assertIn(flag, proc.stderr)
                self.assertIn("Windows-only", proc.stderr)
                with open(os.path.join(data_dir, "prepare.log"), "r", encoding="utf-8") as fp:
                    log_text = fp.read()
                self.assertIn(flag, log_text)
                self.assertIn("Windows-only", log_text)

    def test_prepare_missing_value_for_game_and_data(self):
        with tempfile.TemporaryDirectory() as tmp:
            data_dir = os.path.join(tmp, "data")
            proc = self._run_sh(["--prepare", "--data", data_dir, "--game"])
            self.assertEqual(proc.returncode, 1, proc.stderr)
            self.assertIn("Error: option '--game' requires a value.", proc.stderr)
            self.assertNotIn("shift count out of range", proc.stderr)
            with open(os.path.join(data_dir, "prepare.log"), "r", encoding="utf-8") as fp:
                self.assertIn("Error: option '--game' requires a value.", fp.read())

        with tempfile.TemporaryDirectory() as tmp:
            data_dir = os.path.join(tmp, "default_data")
            proc = self._run_sh(["--prepare", "--data"], env={"RECOMPLAUNCHER_DATA": data_dir})
            self.assertEqual(proc.returncode, 1, proc.stderr)
            self.assertIn("Error: option '--data' requires a value.", proc.stderr)
            self.assertNotIn("shift count out of range", proc.stderr)

    def test_start_mode_missing_value_does_not_create_data_dir(self):
        for flag in ("--game", "--data"):
            with self.subTest(flag=flag), tempfile.TemporaryDirectory() as tmp:
                data_dir = os.path.join(tmp, "should_not_exist")
                proc = self._run_sh([flag], env={"RECOMPLAUNCHER_DATA": data_dir})
                self.assertEqual(proc.returncode, 1, proc.stderr)
                self.assertIn(f"Error: option '{flag}' requires a value.", proc.stderr)
                self.assertIn("Use --help for usage.", proc.stderr)
                self.assertNotIn("Valid --prepare options:", proc.stderr)
                self.assertFalse(os.path.exists(data_dir))

    def test_start_mode_forwards_extra_args_and_env(self):
        with tempfile.TemporaryDirectory() as tmp:
            data_dir = os.path.join(tmp, "data space")
            build_dir = os.path.join(data_dir, "build")
            os.makedirs(build_dir)
            stub_path = os.path.join(build_dir, "kirby_recomp")
            with open(stub_path, "w", encoding="utf-8") as fp:
                fp.write(
                    "#!/usr/bin/env python3\n"
                    "import json, os, sys\n"
                    "print(json.dumps({\n"
                    "    'argv': sys.argv[1:],\n"
                    "    'data': os.environ.get('RECOMPLAUNCHER_DATA'),\n"
                    "    'no_launcher': os.environ.get('NESRECOMP_NO_LAUNCHER'),\n"
                    "}))\n"
                )
            os.chmod(stub_path, os.stat(stub_path).st_mode | stat.S_IXUSR)

            rom_path = os.path.join(tmp, "fake rom.nes")
            proc = self._run_sh(
                ["--game", rom_path, "--data", data_dir, "--smoke", "1", "--custom-flag", "hello world"]
            )
            self.assertEqual(proc.returncode, 0, proc.stderr)
            payload = json.loads(proc.stdout)
            self.assertEqual(
                payload["argv"],
                [rom_path, "--smoke", "1", "--custom-flag", "hello world"],
            )
            self.assertEqual(payload["data"], os.path.realpath(data_dir))
            self.assertEqual(payload["no_launcher"], "1")

            proc_no_game = self._run_sh(["--data", data_dir, "--custom-only"])
            self.assertEqual(proc_no_game.returncode, 0, proc_no_game.stderr)
            payload_no_game = json.loads(proc_no_game.stdout)
            self.assertEqual(payload_no_game["argv"], ["--custom-only"])

    def test_prepare_missing_rom_emits_wrong_input_and_no_rom_cfg(self):
        cases = [
            (["--prepare", "--data", "{data}"], "<none>"),
            (["--prepare", "--game", "{missing}", "--data", "{data}"], "missing rom.nes"),
        ]
        for raw_args, expected_fragment in cases:
            with self.subTest(expected=expected_fragment), tempfile.TemporaryDirectory() as tmp:
                data_dir = os.path.join(tmp, "data")
                missing = os.path.join(tmp, "missing rom.nes")
                args = [
                    data_dir if a == "{data}" else (missing if a == "{missing}" else a)
                    for a in raw_args
                ]
                proc = self._run_sh(args)
                self.assertEqual(proc.returncode, 2, proc.stderr)
                lines = [ln for ln in proc.stderr.splitlines() if ln.strip()]
                self.assertTrue(lines, "expected error output on stderr")
                self.assertTrue(
                    lines[-1].startswith("wrong-input game ROM file not found:"),
                    f"expected final stderr line to be wrong-input game, got: {lines[-1]!r}",
                )
                self.assertIn(expected_fragment, lines[-1])
                self.assertFalse(os.path.exists(os.path.join(data_dir, "rom.cfg")))

    def test_prepare_invalid_rom_emits_wrong_input_last_and_no_rom_cfg(self):
        with tempfile.TemporaryDirectory() as tmp:
            data_dir = os.path.join(tmp, "data")
            bad_rom = os.path.join(tmp, "bad rom.nes")
            with open(bad_rom, "wb") as fp:
                fp.write(b"NES\x1a" + b"\x00" * (786448 - 4))
            proc = self._run_sh(["--prepare", "--game", bad_rom, "--data", data_dir])
            self.assertEqual(proc.returncode, 4, proc.stderr)
            lines = [ln for ln in proc.stderr.splitlines() if ln.strip()]
            self.assertTrue(lines, "expected error output on stderr")
            last = lines[-1]
            self.assertTrue(
                last.startswith("wrong-input game unsupported ROM."),
                f"expected final stderr line to be wrong-input game, got: {last!r}",
            )
            reason = last[len("wrong-input game "):]
            self.assertLessEqual(len(reason), 400, f"reason exceeds Quiver 400-char limit: {len(reason)}")
            self.assertIn("4f20b058", reason.lower())
            self.assertIn("c68f0885", reason.lower())
            self.assertFalse(os.path.exists(os.path.join(data_dir, "rom.cfg")))

    def _stage_mock_install(self, install_dir, make_rc=0):
        os.makedirs(os.path.join(install_dir, "nesrecomp"), exist_ok=True)
        os.makedirs(os.path.join(install_dir, "patches"), exist_ok=True)
        shutil.copy2(SH_SCRIPT, os.path.join(install_dir, "kirby-recomp.sh"))
        os.chmod(os.path.join(install_dir, "kirby-recomp.sh"), 0o755)
        shutil.copy2(MANIFEST, os.path.join(install_dir, "recomplauncher.json"))
        for name in ("game.toml", "game_rev1.toml", "Makefile"):
            with open(os.path.join(install_dir, name), "w", encoding="utf-8") as fp:
                fp.write("# stub\n")
        # Stub NESRecomp exits 1 with no args (passes usability check), creates generated dir when called with ROM.
        recomp = os.path.join(install_dir, "nesrecomp", "NESRecomp")
        with open(recomp, "w", encoding="utf-8") as fp:
            fp.write(
                "#!/usr/bin/env python3\n"
                "import os, sys\n"
                "if len(sys.argv) < 2:\n"
                "    sys.exit(1)\n"
                "os.makedirs('generated', exist_ok=True)\n"
                "open('generated/kirby_full_bank00.c', 'w').close()\n"
            )
        os.chmod(recomp, 0o755)
        patcher = os.path.join(install_dir, "patches", "patch_generated.py")
        with open(patcher, "w", encoding="utf-8") as fp:
            fp.write("import sys\nsys.exit(0)\n")
        # Fake bin dir with gcc (succeeds probe) and make (returns make_rc).
        bin_dir = os.path.join(install_dir, "_fake_bin")
        os.makedirs(bin_dir, exist_ok=True)
        gcc_stub = os.path.join(bin_dir, "gcc")
        with open(gcc_stub, "w", encoding="utf-8") as fp:
            fp.write(
                "#!/usr/bin/env python3\n"
                "import sys\n"
                "if '--version' in sys.argv:\n"
                "    print('gcc (mock) 13.0')\n"
                "sys.exit(0)\n"
            )
        os.chmod(gcc_stub, 0o755)
        make_stub = os.path.join(bin_dir, "make")
        with open(make_stub, "w", encoding="utf-8") as fp:
            fp.write(
                "#!/usr/bin/env python3\n"
                "import sys\n"
                "print('Compiling mock.c')\n"
                "print('Linking kirby_recomp')\n"
                f"sys.exit({make_rc})\n"
            )
        os.chmod(make_stub, 0o755)
        return bin_dir

    def test_prepare_writes_rom_cfg_only_on_success(self):
        with tempfile.TemporaryDirectory() as tmp:
            install_ok = os.path.join(tmp, "install_ok")
            bin_ok = self._stage_mock_install(install_ok, make_rc=0)
            # Bypass only the CRC comparison in the staged copy so no real ROM is needed in CI.
            staged_sh = os.path.join(install_ok, "kirby-recomp.sh")
            with open(staged_sh, "r", encoding="utf-8") as fp:
                sh_src = fp.read()
            patched_src = sh_src.replace("sys.exit(0 if rev else 4)", "rev = 'prg0'; sys.exit(0)")
            self.assertNotEqual(sh_src, patched_src)
            with open(staged_sh, "w", encoding="utf-8") as fp:
                fp.write(patched_src)

            rom_dir = os.path.join(tmp, "rom 100% dir")
            os.makedirs(rom_dir)
            rom_path = os.path.join(rom_dir, "Kirby's Adventure (USA) %test.nes")
            with open(rom_path, "wb") as fp:
                fp.write(b"NES\x1a" + b"\x00" * (786448 - 4))
            rel_rom = os.path.relpath(rom_path, tmp)
            data_ok = os.path.join(tmp, "data ok")

            env_ok = os.environ.copy()
            env_ok["PATH"] = bin_ok + os.pathsep + env_ok.get("PATH", "")
            proc_ok = subprocess.run(
                [staged_sh, "--prepare", "--game", rel_rom, "--data", data_ok],
                cwd=tmp,
                capture_output=True,
                text=True,
                env=env_ok,
            )
            self.assertEqual(proc_ok.returncode, 0, proc_ok.stderr)
            self.assertIn("progress 1.00 ", proc_ok.stdout)
            rom_cfg = os.path.join(data_ok, "rom.cfg")
            self.assertTrue(os.path.isfile(rom_cfg))
            with open(rom_cfg, "rb") as fp:
                raw = fp.read()
            self.assertFalse(raw.startswith(b"\xef\xbb\xbf"), "rom.cfg must not have a UTF-8 BOM")
            expected_abs = os.path.join(os.path.realpath(rom_dir), os.path.basename(rom_path))
            self.assertEqual(raw.decode("utf-8"), expected_abs + "\n")

            # Verify mid-build failure does NOT write rom.cfg
            install_fail = os.path.join(tmp, "install_fail")
            bin_fail = self._stage_mock_install(install_fail, make_rc=1)
            staged_fail_sh = os.path.join(install_fail, "kirby-recomp.sh")
            with open(staged_fail_sh, "w", encoding="utf-8") as fp:
                fp.write(patched_src)
            data_fail = os.path.join(tmp, "data fail")
            env_fail = os.environ.copy()
            env_fail["PATH"] = bin_fail + os.pathsep + env_fail.get("PATH", "")
            proc_fail = subprocess.run(
                [staged_fail_sh, "--prepare", "--game", rom_path, "--data", data_fail],
                capture_output=True,
                text=True,
                env=env_fail,
            )
            self.assertNotEqual(proc_fail.returncode, 0)
            self.assertFalse(os.path.exists(os.path.join(data_fail, "rom.cfg")))


class TestScriptConsistencyAndManifest(unittest.TestCase):
    def test_ps1_has_utf8_bom_and_matching_messages(self):
        with open(PS1_SCRIPT, "rb") as fp:
            raw = fp.read()
        self.assertTrue(raw.startswith(b"\xef\xbb\xbf"), "kirby-recomp.ps1 must keep its UTF-8 BOM for PowerShell 5.1")
        text = raw.decode("utf-8-sig")
        for expected in (
            "Error: unrecognized argument(s) for --prepare:",
            "Valid --prepare options:",
            "--install-w64devkit",
            "--install-python",
            "--help",
            "-h",
            "requires a value.",
            "function Write-Usage",
            "function Initialize-PrepareLog",
            "wrong-input game $err",
            "wrong-input game $reason",
            'Join-Path $DataDir "rom.cfg"',
            "[System.Text.UTF8Encoding]::new($false)",
        ):
            self.assertIn(expected, text)
        self.assertNotIn("Set-Content -LiteralPath $RomCfgPath", text, "rom.cfg must not be written with PS 5.1 UTF-8 BOM")

    def test_manifest_args_match_supported_flags(self):
        with open(MANIFEST, "r", encoding="utf-8") as fp:
            cfg = json.load(fp)
        with open(SH_SCRIPT, "r", encoding="utf-8") as fp:
            sh_text = fp.read()
        with open(PS1_SCRIPT, "r", encoding="utf-8-sig") as fp:
            ps1_text = fp.read()

        for section in ("prepare", "start"):
            for arg in cfg[section]["args"]:
                if arg.startswith("--"):
                    self.assertIn(arg, sh_text, f"{arg} missing from kirby-recomp.sh")
                    self.assertIn(arg, ps1_text, f"{arg} missing from kirby-recomp.ps1")

        for opt in cfg["prepare"].get("options", []):
            os_list = opt.get("os", [])
            for arg in opt.get("args", []):
                if arg.startswith("--"):
                    if "windows" in os_list:
                        self.assertIn(arg, ps1_text, f"{arg} missing from kirby-recomp.ps1")
                    if "linux" in os_list or not os_list:
                        self.assertIn(arg, sh_text, f"{arg} missing from kirby-recomp.sh")


if __name__ == "__main__":
    unittest.main()
