#!/usr/bin/env python3
"""
Unified, idempotent patcher for NESRecomp-generated Kirby's Adventure C sources.

Applies and verifies all enhancement hooks over cleanly regenerated sources:
  1. WideActors (metasprite 16-bit OAM shadow, in-function metasprite tail-call
     to goto, expanded D9C8/D9Dx/bank17-85C5/bank28-8162 culling, edge
     streaming, room init, native spawn filter)
  2. Spatial Stereo SFX (dispatch hooks in kirby_dispatch.c)
  3. Jump Buffer & Coyote Time (state transition, entity loop, post-script hooks)
  4. Ability Colors (OAM shadow clear at $DE09 & dual-OAM reset at $DE2F,
     entity draw range tracking at $CD63)
  5. ROM Stability Fixes (bank28 $A03A attack-table index < 15 guard,
     bank20 $8FA0 PRG0 / $9A43 Rev 1 unbalanced PHP stack pop on C == 1)
"""

import argparse
import glob
import os
import re
import sys


METASPRITE_TARGETS = {
    "DAB1": ("label_DADF", "0x0203", "g_ws_shadow_x16", 1),
    "DB03": ("label_DB31", "0x0303", "g_ws_shadow_0300_x16", 1),
    "DB75": ("label_DBB0", "0x0203", "g_ws_shadow_x16", 1),
    "DBDF": ("label_DC1A", "0x0303", "g_ws_shadow_0300_x16", 2),
    "DC51": ("label_DC85", "0x0203", "g_ws_shadow_x16", 1),
    "DCA9": ("label_DCDD", "0x0303", "g_ws_shadow_0300_x16", 1),
    "DD14": ("label_DD42", "0x0203", "g_ws_shadow_x16", 1),
    "DD66": ("label_DD94", "0x0303", "g_ws_shadow_0300_x16", 1),
}

TAIL_CALL_GOTO_PAIRS = [
    ("DADC", "DAE7"),
    ("DB2E", "DB39"),
    ("DBAD", "DBB8"),
    ("DC17", "DC22"),
    ("DC82", "DC8D"),
    ("DCDA", "DCE5"),
    ("DD3F", "DD4A"),
    ("DD91", "DD9C"),
]


def patch_tail_calls_in_function(func_text: str):
    """Replace metasprite loop tail-calls with local gotos when target label is in the same function."""
    count = 0
    for src, dst in TAIL_CALL_GOTO_PAIRS:
        if f"label_{dst}:;" not in func_text:
            continue
        old = (
            f"/* ${src}: 4C */ nes_instruction_boundary(0x{src}, 3); "
            f"nes_cpu_instruction_boundary(0x{dst}, 2); "
            f"call_by_address_tail(0x{dst}, -1); return;"
        )
        new = (
            f"/* ${src}: 4C */ nes_instruction_boundary(0x{src}, 3); "
            f"nes_cpu_instruction_boundary(0x{dst}, 2); goto label_{dst};"
        )
        if old in func_text:
            occurrences = func_text.count(old)
            func_text = func_text.replace(old, new)
            count += occurrences
    return func_text, count


def patch_wide_actors_file(content: str, stats: dict) -> str:
    # 1. Metasprite 16-bit OAM shadow hooks
    for tag, (tgt_lbl, mem, shadow, vb) in METASPRITE_TARGETS.items():
        pattern = (
            r"(label_" + tag + r":;\n)"
            r"([ \t]*/\*\s*\$" + tag + r": D0 \*/\s*nes_instruction_boundary\(0x"
            + tag + r",\s*2\);\s*if\s*\(!g_cpu\.Z\)\s*\{\s*maybe_trigger_vblank\("
            + str(vb) + r"\);\s*goto\s*" + tgt_lbl + r";\s*\})"
        )

        def repl(m, tag=tag, tgt_lbl=tgt_lbl, mem=mem, shadow=shadow, vb=vb):
            stats["metasprites_applied"] += 1
            indent = "    "
            return (
                f"{m.group(1)}"
                f"{indent}if (g_wide_actors_render_enabled) {{\n"
                f"{indent}    nes_instruction_boundary(0x{tag}, 2);\n"
                f"{indent}    int pad_px = kirby_wide_actors_get_render_pad_px();\n"
                f"{indent}    int16_t sx16 = (int16_t)(((uint16_t)(uint8_t)g_cpu.A << 8) | g_ram[({mem} + g_cpu.X) & 0xFFFF]);\n"
                f"{indent}    if (sx16 < -pad_px || sx16 >= 256 + pad_px) {{\n"
                f"{indent}        maybe_trigger_vblank({vb});\n"
                f"{indent}        goto {tgt_lbl};\n"
                f"{indent}    }}\n"
                f"{indent}    {shadow}[(g_cpu.X >> 2) & 0x3F] = sx16;\n"
                f"{indent}}} else {{\n"
                f"    {m.group(2)}\n"
                f"{indent}}}"
            )

        content = re.sub(pattern, repl, content)

        # Migrate legacy metasprite hooks from g_wide_actors_enabled -> g_wide_actors_render_enabled
        legacy_meta = (
            f"label_{tag}:;\n"
            f"    if (g_wide_actors_enabled) {{\n"
            f"        nes_instruction_boundary(0x{tag}, 2);\n"
            f"        int pad_px = kirby_wide_actors_get_pad_px();"
        )
        new_meta = (
            f"label_{tag}:;\n"
            f"    if (g_wide_actors_render_enabled) {{\n"
            f"        nes_instruction_boundary(0x{tag}, 2);\n"
            f"        int pad_px = kirby_wide_actors_get_render_pad_px();"
        )
        if legacy_meta in content:
            stats["metasprites_applied"] += content.count(legacy_meta)
            content = content.replace(legacy_meta, new_meta)

    # 2. In-function metasprite tail-calls -> local goto (avoids loop disruption)
    # Split cleanly at top-level function definitions ("void func_..." or "static void func_...")
    parts = re.split(r"(?m)^(?=(?:static )?void func_)", content)
    if len(parts) > 1:
        rebuilt = [parts[0]]
        for fn in parts[1:]:
            fn_new, n = patch_tail_calls_in_function(fn)
            stats["tail_gotos_applied"] += n
            rebuilt.append(fn_new)
        content = "".join(rebuilt)

    # Upgrade legacy culling blocks to selective kirby_wide_actors_get_cull_bounds()
    content = content.replace(
        "sx16 < -16 - pad_px || sx16 > 271 + pad_px",
        "sx16 < -40 - pad_px || sx16 > 295 + pad_px",
    )
    legacy_cull_block = (
        "    if (g_wide_actors_enabled) {\n"
        "        int pad_px = kirby_wide_actors_get_pad_px();\n"
        "        int16_t sx16 = (int16_t)(((uint16_t)nes_read(0x6B) << 8) | nes_read(0x6A));\n"
        "        if (sx16 < -40 - pad_px || sx16 > 295 + pad_px) {\n"
        "            maybe_trigger_vblank(2);\n"
        "            goto label_DA01;\n"
        "        } else {\n"
        "            maybe_trigger_vblank(1);\n"
        "            goto label_D9E0;\n"
        "        }\n"
        "    }"
    )
    selective_cull_block = (
        "    if (g_wide_actors_enabled || g_wide_actors_render_enabled) {\n"
        "        int _wa_min_x, _wa_max_x;\n"
        "        if (kirby_wide_actors_get_cull_bounds(g_cpu.X, &_wa_min_x, &_wa_max_x)) {\n"
        "            int16_t sx16 = (int16_t)(((uint16_t)nes_read(0x6B) << 8) | nes_read(0x6A));\n"
        "            if (sx16 < _wa_min_x || sx16 > _wa_max_x) {\n"
        "                maybe_trigger_vblank(2);\n"
        "                goto label_DA01;\n"
        "            } else {\n"
        "                maybe_trigger_vblank(1);\n"
        "                goto label_D9E0;\n"
        "            }\n"
        "        }\n"
        "    }"
    )
    if legacy_cull_block in content:
        stats["cull_d9c8_applied"] += content.count(legacy_cull_block)
        content = content.replace(legacy_cull_block, selective_cull_block)

    # 3. Culling at 0xD9C8
    cull_pattern = (
        r"(/\*\s*\$D9C8: 85 \*/\s*nes_instruction_boundary\(0xD9C8,\s*3\);\s*nes_write\(0x6B,\s*g_cpu\.A\);)"
    )
    pos = 0
    new_parts = []
    for m in re.finditer(cull_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end():m.end() + 180]
        if "kirby_wide_actors_get_cull_bounds" not in after and "if (g_wide_actors_enabled)" not in after:
            stats["cull_d9c8_applied"] += 1
            new_parts.append(f"{m.group(1)}\n{selective_cull_block}")
        else:
            new_parts.append(m.group(1))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # 4. Remaining bank31 D9xx culling entrypoints (D9D0, D9D2, D9D4, D9D8, D9DA, D9DC)
    #    Handles both direct bodies (PRG0) and shared-body dispatch wrappers (Rev 1).
    d9dx_pattern = (
        r"(void func_D9D[0248AC]\(void\) \{\n"
        r"(?:#ifdef RECOMP_STACK_TRACKING\n"
        r"    recomp_stack_push\(\"func_D9D[0248AC]\"\);\n"
        r"#endif\n)?"
        r"label_D9D[0248AC]:;)"
    )
    pos = 0
    new_parts = []
    for m in re.finditer(d9dx_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end():m.end() + 180]
        if "kirby_wide_actors_get_cull_bounds" not in after and "if (g_wide_actors_enabled)" not in after:
            stats["cull_d9dx_applied"] += 1
            new_parts.append(f"{m.group(1)}\n{selective_cull_block}")
        else:
            new_parts.append(m.group(1))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # Also patch switch-case entrypoints inside shared *_body functions when func_D9D* delegates.
    d9dx_wrappers = re.findall(
        r"void (func_D9D[0248AC])\(void\) \{\n"
        r"(?:#ifdef RECOMP_STACK_TRACKING\n    recomp_stack_push\(\"[^\"]+\"\);\n#endif\n)?"
        r"    (func_[A-Za-z0-9_]+_body)\((\d+)\);",
        content,
    )
    for fn_name, owner_body, case_id in d9dx_wrappers:
        tgt_lbl = fn_name.replace("func_", "label_")
        case_pat = rf"(case {case_id}:) goto {tgt_lbl};"
        case_m = re.search(case_pat, content)
        if case_m:
            stats["cull_d9dx_applied"] += 1
            case_repl = (
                f"case {case_id}: {{\n"
                f"{selective_cull_block}\n"
                f"    goto {tgt_lbl};\n"
                f"    }}"
            )
            content = content[:case_m.start()] + case_repl + content[case_m.end():]

    # 5. Warp Star / bank17 bounds check in func_85C5_b17 right after label_85C9 X load
    legacy_b17_85c5_block = (
        "    if (g_wide_actors_enabled) {\n"
        "        int pad_px = kirby_wide_actors_get_pad_px();\n"
        "        uint16_t ax = ((uint16_t)nes_read((0x6086 + g_cpu.X) & 0xFFFF) << 8) | nes_read((0x6074 + g_cpu.X) & 0xFFFF);\n"
        "        uint16_t cam_x = ((uint16_t)nes_read(0xDE) << 8) | nes_read(0xDD);\n"
        "        int32_t dx = (int32_t)(int16_t)(ax - cam_x);\n"
        "        if (dx < -40 - pad_px || dx > 295 + pad_px) {\n"
        "            goto label_860C;\n"
        "        } else {\n"
        "            goto label_85EF;\n"
        "        }\n"
        "    }"
    )
    new_b17_85c5_block = (
        "    if (g_wide_actors_enabled) {\n"
        "        int pad_px = kirby_wide_actors_get_pad_px();\n"
        "        uint16_t ax = ((uint16_t)nes_read((0x6086 + g_cpu.X) & 0xFFFF) << 8) | nes_read((0x6074 + g_cpu.X) & 0xFFFF);\n"
        "        uint16_t cam_x = ((uint16_t)nes_read(0xDE) << 8) | nes_read(0xDD);\n"
        "        int32_t dx = (int32_t)(int16_t)(ax - cam_x);\n"
        "        int is_ws = (nes_read((0x6128 + g_cpu.X) & 0xFFFF) == 0x06);\n"
        "        int min_dx = is_ws ? -pad_px : (-40 - pad_px);\n"
        "        int max_dx = is_ws ? (255 + pad_px) : (295 + pad_px);\n"
        "        if (dx < min_dx || dx > max_dx) {\n"
        "            goto label_860C;\n"
        "        } else {\n"
        "            goto label_85EF;\n"
        "        }\n"
        "    }"
    )
    if legacy_b17_85c5_block in content:
        stats["b17_85c5_applied"] += content.count(legacy_b17_85c5_block)
        content = content.replace(legacy_b17_85c5_block, new_b17_85c5_block)

    b17_85c5_pattern = (
        r"(label_85C9:;\n"
        r"[ \t]*/\*\s*\$85C9:\s*A6\s*\*/\s*nes_instruction_boundary\(0x85C9,\s*3\);\s*g_cpu\.X = nes_read\(0x6E\);\s*FLAG_NZ\(g_cpu\.X\);)"
    )
    pos = 0
    new_parts = []
    for m in re.finditer(b17_85c5_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end():m.end() + 150]
        if "if (g_wide_actors_enabled)" not in after:
            stats["b17_85c5_applied"] += 1
            new_parts.append(f"{m.group(1)}\n{new_b17_85c5_block}")
        else:
            new_parts.append(m.group(1))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # 5a. Bank 17 Warp Star despawn lock clear at label_A0AD (func_A043_b17)
    b17_a0ad_pattern = (
        r"(label_A0AD:;\n)"
        r"([ \t]*/\*\s*\$A0AD:\s*A9\s*\*/\s*nes_instruction_boundary\(0xA0AD,\s*2\);\s*g_cpu\.A = 0x23;\s*FLAG_NZ\(g_cpu\.A\);)"
    )
    pos = 0
    new_parts = []
    for m in re.finditer(b17_a0ad_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end(1):m.end(1) + 140]
        if "kirby_wide_actors_on_warpstar_despawn" not in after:
            stats["b17_a0ad_applied"] += 1
            new_parts.append(
                f"{m.group(1)}"
                "    if (g_wide_actors_enabled) {\n"
                "        kirby_wide_actors_on_warpstar_despawn(nes_read(0x6E));\n"
                "    }\n"
                f"{m.group(2)}"
            )
        else:
            new_parts.append(m.group(0))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # 5b. Bank 28 hub door horizontal culling at label_8162
    b28_8162_pattern = (
        r"(label_8162:;\n)"
        r"([ \t]*/\*\s*\$8162:\s*F0\s*\*/\s*nes_instruction_boundary\(0x8162,\s*2\);\s*"
        r"if\s*\(g_cpu\.Z\)\s*\{\s*maybe_trigger_vblank\(1\);\s*goto\s*label_816C;\s*\})"
    )
    pos = 0
    new_parts = []
    for m in re.finditer(b28_8162_pattern, content):
        new_parts.append(content[pos:m.start()])
        stats["b28_8162_applied"] += 1
        new_parts.append(
            f"{m.group(1)}"
            "    if (g_wide_actors_enabled) {\n"
            "        int pad_px = kirby_wide_actors_get_pad_px();\n"
            "        int16_t sx16 = (int16_t)(((uint16_t)nes_read(0x6B) << 8) | nes_read(0x6A));\n"
            "        int right_max = (pad_px > 0) ? (295 + pad_px) : 255;\n"
            "        if (sx16 < -128 - pad_px || sx16 > right_max) {\n"
            "            maybe_trigger_vblank(1);\n"
            "            goto label_817B;\n"
            "        } else {\n"
            "            maybe_trigger_vblank(1);\n"
            "            goto label_816C;\n"
            "        }\n"
            "    }\n"
            f"{m.group(2)}"
        )
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # 6. Streaming 2nd pass before label_E9B5
    stream_pattern = r"((\n)[ \t]*(label_E9B5:;))"
    pos = 0
    new_parts = []
    for m in re.finditer(stream_pattern, content):
        new_parts.append(content[pos:m.start()])
        before = content[max(0, m.start() - 180):m.start()]
        if "kirby_wide_actors_stream_wide_edge" not in before:
            stats["stream_applied"] += 1
            new_parts.append(
                f"{m.group(2)}    if (g_wide_actors_enabled) {{\n"
                "        int scrolling_right = ((int8_t)(nes_read(0xDD) - nes_read(0x057B)) >= 0);\n"
                "        kirby_wide_actors_stream_wide_edge(scrolling_right);\n"
                "    }\n"
                f"    {m.group(3)}"
            )
        else:
            new_parts.append(m.group(1))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # 7. Migrate legacy room-init hook from label_E902 -> label_E93F (after native 4:3 loop)
    legacy_e902_pattern = (
        r"(label_E902:;\n[ \t]*/\*\s*\$E902:\s*85\s*\*/\s*nes_instruction_boundary\(0xE902,\s*3\);\s*nes_write\(0x00,\s*g_cpu\.A\);)"
        r"\n    if \(g_wide_actors_enabled\) \{\n        kirby_wide_actors_hook_room_init\(\);\n    \}"
    )
    content, n_removed = re.subn(legacy_e902_pattern, r"\1", content)
    if n_removed:
        stats["room_init_removed"] += n_removed

    room_init_e93f_pattern = (
        r"(label_E93F:;\n)"
        r"([ \t]*/\*\s*\$E93F:\s*20\s*\*/\s*nes_instruction_boundary\(0xE93F,\s*6\);)"
    )
    pos = 0
    new_parts = []
    for m in re.finditer(room_init_e93f_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end(1):m.end(1) + 120]
        if "kirby_wide_actors_hook_room_init" not in after:
            stats["room_init_applied"] += 1
            new_parts.append(
                f"{m.group(1)}"
                "    if (g_wide_actors_enabled) {\n"
                "        kirby_wide_actors_hook_room_init();\n"
                "    }\n"
                f"{m.group(2)}"
            )
        else:
            new_parts.append(m.group(0))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # 7b. Room-load lock reset hook at label_E6AE (before 12-row func_E8DC loop)
    room_load_pattern = (
        r"(label_E6AE:;\n)"
        r"([ \t]*/\*\s*\$E6AE:\s*A9\s*\*/\s*nes_instruction_boundary\(0xE6AE,\s*2\);\s*g_cpu\.A = 0x0C;\s*FLAG_NZ\(g_cpu\.A\);)"
    )
    pos = 0
    new_parts = []
    for m in re.finditer(room_load_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end(1):m.end(1) + 120]
        if "kirby_wide_actors_on_room_load" not in after:
            stats["room_load_applied"] += 1
            new_parts.append(
                f"{m.group(1)}"
                "    if (g_wide_actors_enabled) {\n"
                "        kirby_wide_actors_on_room_load();\n"
                "    }\n"
                f"{m.group(2)}"
            )
        else:
            new_parts.append(m.group(0))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # 8. Native spawn filter at label_E9BB
    e9bb_pattern = (
        r"(label_E9BB:;\n)([ \t]*/\*\s*\$E9BB:\s*84\s*\*/\s*nes_instruction_boundary\(0xE9BB,\s*3\);\s*nes_write\(0x03,\s*g_cpu\.Y\);)"
    )
    pos = 0
    new_parts = []
    for m in re.finditer(e9bb_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end():m.end() + 150]
        before = content[max(0, m.start() - 10):m.end()]
        if "kirby_wide_actors_allow_native_spawn" not in after and "kirby_wide_actors_allow_native_spawn" not in before:
            stats["e9bb_applied"] += 1
            new_parts.append(
                f"{m.group(1)}"
                "    if (g_wide_actors_enabled && !kirby_wide_actors_allow_native_spawn()) {\n"
                "        nes_instruction_boundary(0xEA86, 6);\n"
                "        { g_cpu.S++; uint8_t _rts_lo = g_ram[0x100 + g_cpu.S]; g_cpu.S++; uint8_t _rts_hi = g_ram[0x100 + g_cpu.S]; g_rts_target = (uint16_t)(((uint16_t)_rts_hi << 8) | _rts_lo); }\n"
                "#ifdef RECOMP_STACK_TRACKING\n"
                "        recomp_stack_pop();\n"
                "#endif\n"
                "        return;\n"
                "    }\n"
                f"    {m.group(2)}"
            )
        else:
            new_parts.append(m.group(0))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # 8b. Immediate native spawn commit hook right after $EA56
    ea56_pattern = (
        r"(/\*\s*\$EA56:\s*99\s*\*/\s*nes_instruction_boundary\(0xEA56,\s*5\);\s*nes_write\(\(0x0576 \+ g_cpu\.Y\) & 0xFFFF,\s*g_cpu\.A\);)"
    )
    pos = 0
    new_parts = []
    for m in re.finditer(ea56_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end():m.end() + 120]
        if "kirby_wide_actors_on_native_spawn_committed" not in after:
            stats["ea56_applied"] += 1
            new_parts.append(
                f"{m.group(1)}\n"
                "    if (g_wide_actors_enabled) {\n"
                "        kirby_wide_actors_on_native_spawn_committed(g_cpu.A);\n"
                "    }"
            )
        else:
            new_parts.append(m.group(1))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    return content


def patch_jump_assist_file(content: str, stats: dict) -> str:
    # 1. State transition hook at label_ACEE (bank 16, regardless of dedup owner name)
    acee_pattern = (
        r"(label_ACEE:;)\n"
        r"([ \t]*/\*\s*\$ACEE:\s*BD\s*\*/\s*nes_instruction_boundary\(0xACEE,\s*4\);)"
    )

    def acee_repl(m):
        stats["ja_acee_applied"] += 1
        return (
            f"{m.group(1)}\n"
            "    {\n"
            "        extern int g_mmc3_win_bank8k[4];\n"
            "        extern void kirby_jump_assist_on_state_transition(uint8_t *state_reg);\n"
            "        if (g_mmc3_win_bank8k[0] == 0x21 || g_mmc3_win_bank8k[1] == 0x21)\n"
            "            kirby_jump_assist_on_state_transition(&g_cpu.X);\n"
            "    }\n"
            f"{m.group(2)}"
        )

    if "kirby_jump_assist_on_state_transition" not in content:
        content = re.sub(acee_pattern, acee_repl, content, count=1)

    # 1a. Jump Buffer native hook at label_AAE8 (bank 16, regardless of dedup owner name)
    aae8_pattern = (
        r"(label_AAE8:;)\n"
        r"([ \t]*/\*\s*\$AAE8:\s*A5\s*\*/\s*nes_instruction_boundary\(0xAAE8,\s*3\);\s*g_cpu\.A = nes_read\(0xE7\);\s*FLAG_NZ\(g_cpu\.A\);)"
    )

    def aae8_repl(m):
        stats["ja_aae8_applied"] += 1
        return (
            f"{m.group(1)}\n"
            "    {\n"
            "        extern int g_mmc3_win_bank8k[4];\n"
            "        extern int kirby_jump_assist_consume_jump_buffer(void);\n"
            "        if ((g_mmc3_win_bank8k[0] == 0x21 || g_mmc3_win_bank8k[1] == 0x21) &&\n"
            "            kirby_jump_assist_consume_jump_buffer()) {\n"
            "            g_cpu.A = 0x80;\n"
            "            g_cpu.N = 1;\n"
            "            g_cpu.Z = 0;\n"
            "            nes_instruction_boundary(0xAAE8, 7);\n"
            "            maybe_trigger_vblank(1);\n"
            "            goto label_AAF0;\n"
            "        }\n"
            "    }\n"
            f"{m.group(2)}"
        )

    if "kirby_jump_assist_consume_jump_buffer" not in content:
        content = re.sub(aae8_pattern, aae8_repl, content, count=1)

    # 1b. HoverButton inflate hook at label_AB06 (bank 16, regardless of dedup owner name)
    ab06_pattern = (
        r"(label_AB06:;)\n"
        r"([ \t]*/\*\s*\$AB06:\s*A5\s*\*/\s*nes_instruction_boundary\(0xAB06,\s*3\);\s*g_cpu\.A = nes_read\(0xE6\);\s*FLAG_NZ\(g_cpu\.A\);)"
    )

    def ab06_repl(m):
        stats["ja_ab06_applied"] += 1
        return (
            f"{m.group(1)}\n"
            "    {\n"
            "        extern int g_mmc3_win_bank8k[4];\n"
            "        extern int kirby_jump_assist_get_hover_button_mode(void);\n"
            "        extern int kirby_jump_assist_eval_inflate_input(uint8_t *out_a);\n"
            "        if ((g_mmc3_win_bank8k[0] == 0x21 || g_mmc3_win_bank8k[1] == 0x21) &&\n"
            "            kirby_jump_assist_get_hover_button_mode() != 0) {\n"
            "            int _hb_trig = kirby_jump_assist_eval_inflate_input(&g_cpu.A);\n"
            "            FLAG_NZ(g_cpu.A);\n"
            "            nes_instruction_boundary(0xAB06, 7);\n"
            "            if (_hb_trig) { maybe_trigger_vblank(1); goto label_AB0E; }\n"
            "            goto label_AB0C;\n"
            "        }\n"
            "    }\n"
            f"{m.group(2)}"
        )

    if "kirby_jump_assist_eval_inflate_input" not in content:
        content = re.sub(ab06_pattern, ab06_repl, content, count=1)

    # 1c. HoverButton flap mask hooks in func_A883_b16 (label_A88F) and func_A9F7_b16_body (label_A9F9)
    for lbl, stat_key in (("A88F", "ja_a88f_applied"), ("A9F9", "ja_a9f9_applied")):
        flap_pat = (
            r"(label_" + lbl + r":;)\n"
            r"([ \t]*/\*\s*\$" + lbl + r":\s*29\s*\*/\s*nes_instruction_boundary\(0x" + lbl + r",\s*2\);\s*)g_cpu\.A &= 0x88; FLAG_NZ\(g_cpu\.A\);"
        )

        def flap_repl(m, stat_key=stat_key):
            stats[stat_key] += 1
            return (
                f"{m.group(1)}\n"
                f"{m.group(2)}"
                "{ extern int g_mmc3_win_bank8k[4]; extern uint8_t kirby_jump_assist_hover_flap_mask(void); "
                "uint8_t _hb_mask = (g_mmc3_win_bank8k[0] == 0x21 || g_mmc3_win_bank8k[1] == 0x21) ? kirby_jump_assist_hover_flap_mask() : 0x88; "
                "g_cpu.A &= _hb_mask; FLAG_NZ(g_cpu.A); }"
            )

        if f"label_{lbl}:;" in content:
            content = re.sub(flap_pat, flap_repl, content, count=1)

    # 2. Entity loop enter hook in func_CCE5_body (bank 31)
    cce5_pattern = (
        r"(void func_CCE5_body\(int _entry\) \{[\s\S]*?label_CCE5:;)\n"
        r"([ \t]*/\*\s*\$CCE5:\s*20\s*\*/\s*nes_instruction_boundary\(0xCCE5,\s*6\);)"
    )

    def cce5_repl(m):
        stats["ja_cce5_applied"] += 1
        return (
            f"{m.group(1)}\n"
            "    { extern void kirby_jump_assist_on_entity_loop_enter(void); kirby_jump_assist_on_entity_loop_enter(); }\n"
            f"{m.group(2)}"
        )

    if "kirby_jump_assist_on_entity_loop_enter" not in content:
        content = re.sub(cce5_pattern, cce5_repl, content, count=1)

    # 3. Post-script hook in func_CD24_body (PRG0) or func_CD24 (Rev 1) — strictly scoped
    if "void func_CD24_body(int _entry) {" in content or "void func_CD24(void) {" in content:
        parts = re.split(r"(?m)^(?=(?:static )?void func_)", content)
        rebuilt = [parts[0]]
        for fn in parts[1:]:
            is_cd24_body = fn.startswith("void func_CD24_body(int _entry) {")
            is_cd24_direct = fn.startswith("void func_CD24(void) {") and "label_CD91:;" in fn and "label_CD7E:;" in fn
            if is_cd24_body or is_cd24_direct:
                if "kirby_jump_assist_post_script" not in fn:
                    if is_cd24_body:
                        fn, n1 = re.subn(
                            r"(void func_CD24_body\(int _entry\) \{\n)(    switch \(_entry\) \{)",
                            r"\1    int _ja_post_script_ran = 0;\n\2",
                            fn,
                            count=1,
                        )
                    else:
                        fn, n1 = re.subn(
                            r"(void func_CD24\(void\) \{\n(?:#ifdef RECOMP_STACK_TRACKING\n    recomp_stack_push\(\"func_CD24\"\);\n#endif\n)?)(label_CD24:;)",
                            r"\1    int _ja_post_script_ran = 0;\n\2",
                            fn,
                            count=1,
                        )
                    if n1 == 0 and "int _ja_post_script_ran = 0;" in fn:
                        n1 = 1
                    cd91_pattern = (
                        r"(label_CD91:;)\n"
                        r"([ \t]*/\*\s*\$CD91:\s*A6\s*\*/\s*nes_instruction_boundary\(0xCD91,\s*3\);\s*g_cpu\.X = nes_read\(0x6E\);\s*FLAG_NZ\(g_cpu\.X\);)"
                    )
                    cd91_repl = (
                        r"\1\n"
                        "    if (!_ja_post_script_ran) {\n"
                        "        extern int kirby_jump_assist_post_script(void);\n"
                        "        if (kirby_jump_assist_post_script()) {\n"
                        "            _ja_post_script_ran = 1;\n"
                        "            g_cpu.X = nes_read(0x6E);\n"
                        "            goto label_CD7E;\n"
                        "        }\n"
                        "    }\n"
                        r"\2"
                    )
                    fn, n2 = re.subn(cd91_pattern, cd91_repl, fn, count=1)
                    if n1 == 1 and n2 == 1:
                        stats["ja_cd91_applied"] += 1
            rebuilt.append(fn)
        content = "".join(rebuilt)

    return content


def patch_ability_colors_file(content: str, stats: dict) -> str:
    """Instrument bank31 OAM clear ($DE09) and entity draw ($CD63) for exact Kirby slot ownership."""
    de09_old = (
        "label_DE09:;\n"
        "    /* $DE09: 84 */ nes_instruction_boundary(0xDE09, 3); nes_write(0x68, g_cpu.Y);\n"
    )
    de09_v1 = (
        "label_DE09:;\n"
        "    /* $DE09: 84 */ nes_instruction_boundary(0xDE09, 3); nes_write(0x68, g_cpu.Y); "
        "kirby_ability_colors_clear_shadow(g_ram[0x603D] & 1);\n"
    )
    de09_new = (
        "label_DE09:;\n"
        "    /* $DE09: 84 */ nes_instruction_boundary(0xDE09, 3); nes_write(0x68, g_cpu.Y); "
        "kirby_ability_colors_clear_shadow(g_sram[0x603D - 0x6000] & 1);\n"
    )
    if de09_v1 in content:
        stats["ac_de09_applied"] += content.count(de09_v1)
        content = content.replace(de09_v1, de09_new)
    if de09_old in content:
        stats["ac_de09_applied"] += content.count(de09_old)
        content = content.replace(de09_old, de09_new)

    de2f_old = (
        "label_DE2F:;\n"
        "    /* $DE2F: A9 */ nes_instruction_boundary(0xDE2F, 2); g_cpu.A = 0xFC; FLAG_NZ(g_cpu.A);\n"
    )
    de2f_new = (
        "label_DE2F:;\n"
        "    /* $DE2F: A9 */ nes_instruction_boundary(0xDE2F, 2); g_cpu.A = 0xFC; FLAG_NZ(g_cpu.A); "
        "kirby_ability_colors_reset_masks();\n"
    )
    if de2f_old in content:
        stats["ac_de2f_applied"] += content.count(de2f_old)
        content = content.replace(de2f_old, de2f_new)

    cd63_old = (
        "label_CD63:;\n"
        "    /* $CD63: 20 */ nes_instruction_boundary(0xCD63, 6); { uint8_t _cbs = g_cpu.S; "
        "uint64_t _irq_epoch = runtime_get_interrupt_epoch(); g_rti_target = 0; g_rti_source = 0; "
        "g_rti_bank = -1; uint16_t _rp = (uint16_t)(g_code_window_base | 0x0D65); "
        "g_ram[0x100 + g_cpu.S] = (uint8_t)(_rp >> 8); g_cpu.S--; "
        "g_ram[0x100 + g_cpu.S] = (uint8_t)_rp; g_cpu.S--; "
        "if (!nes_dispatch_call(0xD7AB, -1)) g_cpu.S += 2;\n"
    )
    cd63_v1 = (
        "label_CD63:;\n"
        "    /* $CD63: 20 */ nes_instruction_boundary(0xCD63, 6); { uint8_t _cbs = g_cpu.S; "
        "uint8_t _ac_68 = g_ram[0x68]; uint8_t _ac_69 = g_ram[0x69]; uint8_t _ac_ent = g_ram[0x6E]; "
        "uint64_t _irq_epoch = runtime_get_interrupt_epoch(); g_rti_target = 0; g_rti_source = 0; "
        "g_rti_bank = -1; uint16_t _rp = (uint16_t)(g_code_window_base | 0x0D65); "
        "g_ram[0x100 + g_cpu.S] = (uint8_t)(_rp >> 8); g_cpu.S--; "
        "g_ram[0x100 + g_cpu.S] = (uint8_t)_rp; g_cpu.S--; "
        "if (!nes_dispatch_call(0xD7AB, -1)) g_cpu.S += 2; "
        "kirby_ability_colors_mark_oam_range(g_ram[0x603D] & 1, _ac_ent, _ac_68, g_ram[0x68], _ac_69, g_ram[0x69]);\n"
    )
    cd63_new = (
        "label_CD63:;\n"
        "    /* $CD63: 20 */ nes_instruction_boundary(0xCD63, 6); { uint8_t _cbs = g_cpu.S; "
        "uint8_t _ac_68 = g_ram[0x68]; uint8_t _ac_69 = g_ram[0x69]; uint8_t _ac_ent = g_ram[0x6E]; "
        "uint16_t _ac_draw = (uint16_t)g_sram[0x6038 - 0x6000] | ((uint16_t)g_sram[0x6039 - 0x6000] << 8); "
        "uint64_t _irq_epoch = runtime_get_interrupt_epoch(); g_rti_target = 0; g_rti_source = 0; "
        "g_rti_bank = -1; uint16_t _rp = (uint16_t)(g_code_window_base | 0x0D65); "
        "g_ram[0x100 + g_cpu.S] = (uint8_t)(_rp >> 8); g_cpu.S--; "
        "g_ram[0x100 + g_cpu.S] = (uint8_t)_rp; g_cpu.S--; "
        "if (!nes_dispatch_call(0xD7AB, -1)) g_cpu.S += 2; "
        "kirby_ability_colors_mark_oam_range(g_sram[0x603D - 0x6000] & 1, _ac_ent, _ac_draw, _ac_68, g_ram[0x68], _ac_69, g_ram[0x69]);\n"
    )
    if cd63_v1 in content:
        stats["ac_cd63_applied"] += content.count(cd63_v1)
        content = content.replace(cd63_v1, cd63_new)
    if cd63_old in content:
        stats["ac_cd63_applied"] += content.count(cd63_old)
        content = content.replace(cd63_old, cd63_new)

    return content


def patch_ability_retention_file(content: str, stats: dict) -> str:
    """Apply Keep Ability on Hit hook in bank16 func_BDFD_b16 ($BE2D..$BE2F)."""
    be2d_old = (
        "label_BE2D:;\n"
        "    /* $BE2D: D0 */ nes_instruction_boundary(0xBE2D, 2); if (!g_cpu.Z) { maybe_trigger_vblank(1); goto label_BE50; }\n"
        "label_BE2F:;\n"
    )
    be2d_new = (
        "label_BE2D:;\n"
        "    /* $BE2D: D0 */ nes_instruction_boundary(0xBE2D, 2); if (!g_cpu.Z) { maybe_trigger_vblank(1); goto label_BE50; }\n"
        "    {\n"
        "        extern int g_mmc3_win_bank8k[4];\n"
        "        extern int kirby_ability_retention_should_keep_on_damage(void);\n"
        "        if ((g_mmc3_win_bank8k[0] == 0x21 || g_mmc3_win_bank8k[1] == 0x21) &&\n"
        "            kirby_ability_retention_should_keep_on_damage()) {\n"
        "            goto label_BE50;\n"
        "        }\n"
        "    }\n"
        "label_BE2F:;\n"
    )
    if be2d_old in content:
        stats["ar_be2d_applied"] += content.count(be2d_old)
        content = content.replace(be2d_old, be2d_new)
    return content


def patch_rom_stability_file(content: str, stats: dict) -> str:
    """Apply ROM bug fixes verified against USA PRG0 and USA Rev 1 (bank20 unbalanced stack, bank28 attack table OOB)."""
    # 1. Bank 20 unbalanced PHP stack leak on C == 1 (Mr. Shine & Mr. Bright, 8K bank 40):
    #    - USA PRG0: func_8F78_b20 ($8F9C PHP; $8F9D JSR $AE24; $8FA0 BCS $8FC5 skips $8FA2 PLP)
    #    - USA Rev 1: func_9A1B_b20 ($9A3F PHP; $9A40 JSR $B8C7; $9A43 BCS $9A68 skips $9A45 PLP)
    for bcs_addr, tgt_addr in (("8FA0", "8FC5"), ("9A43", "9A68")):
        b20_old = (
            f"label_{bcs_addr}:;\n"
            f"    /* ${bcs_addr}: B0 */ nes_instruction_boundary(0x{bcs_addr}, 2); "
            f"if (g_cpu.C) {{ maybe_trigger_vblank(1); goto label_{tgt_addr}; }}\n"
        )
        b20_new = (
            f"label_{bcs_addr}:;\n"
            f"    /* ${bcs_addr}: B0 */ nes_instruction_boundary(0x{bcs_addr}, 2); "
            f"if (g_cpu.C) {{ g_cpu.S++; maybe_trigger_vblank(1); goto label_{tgt_addr}; }}\n"
        )
        if b20_old in content:
            stats["rom_8fa0_applied"] += content.count(b20_old)
            content = content.replace(b20_old, b20_new)

    # 2. Bank 28 func_A02E_b28 ($A03A reads 15-entry jump tables $8051,X / $8060,X; guard X < 15)
    b28_a03a_old = (
        "label_A03A:;\n"
        "    /* $A03A: BD */ nes_instruction_boundary(0xA03A, 4); g_cpu.A = nes_read((0x8051 + g_cpu.X) & 0xFFFF); FLAG_NZ(g_cpu.A);\n"
    )
    b28_a03a_new = (
        "label_A03A:;\n"
        "    if (g_cpu.X >= 15) { goto label_A045; }\n"
        "    /* $A03A: BD */ nes_instruction_boundary(0xA03A, 4); g_cpu.A = nes_read((0x8051 + g_cpu.X) & 0xFFFF); FLAG_NZ(g_cpu.A);\n"
    )
    if b28_a03a_old in content:
        stats["rom_a03a_applied"] += content.count(b28_a03a_old)
        content = content.replace(b28_a03a_old, b28_a03a_new)

    return content


def patch_rev1_bank17_continuation(content: str, stats: dict) -> str:
    """Handle Rev 1 bank17 split-function tail jump at $98E7 (func_98D2_b17).

    In USA Rev 1, func_97EF_b17 pushes $98EF ($98F0 - 1) and tail-jumps to
    func_98D2_b17 ($9814), which dispatches via $98E7: JMP ($6038). Because
    func_98D2_b17 starts after the push, codegen emits call_by_address_tail
    instead of nes_dispatch_indirect_continuation. On return from the table
    target (which already popped $98EF), execute the full $98F0..$98FB
    epilogue inline (PHP; PHA; LDX $0A; LDA $98FC,X; STA $00; PLA; PLP; RTS),
    including popping func_97EF_b17's caller return address from the 6502 stack.
    """
    pat = (
        r"(label_98E7:;\n"
        r"[ \t]*/\*\s*\$98E7:\s*6C\s*\*/\s*nes_instruction_boundary\(0x98E7,\s*5\);\s*\{\s*"
        r"uint16_t _jt = nes_read16_jmpbug\(0x6038\);\s*nes_cpu_instruction_boundary\(_jt,\s*2\);\s*)"
        r"(?:call_by_address_tail\(_jt,\s*-1\);\s*return;\s*\}"
        r"|if \(nes_dispatch_indirect_continuation\(_jt,\s*17,\s*0x98EF\)\) \{ "
        r"g_cpu\.X = nes_read\(0x0A\); "
        r"nes_write\(0x00, nes_read\(\(0x98FC \+ g_cpu\.X\) & 0xFFFF\)\); "
        r"\} return; \})"
    )
    repl = (
        r"\1if (nes_dispatch_indirect_continuation(_jt, 17, 0x98EF)) { "
        r"nes_instruction_boundary(0x98F0, 3); "
        r"nes_instruction_boundary(0x98F1, 3); "
        r"nes_instruction_boundary(0x98F2, 3); g_cpu.X = nes_read(0x0A); "
        r"nes_instruction_boundary(0x98F4, 4); "
        r"nes_instruction_boundary(0x98F7, 3); nes_write(0x00, nes_read((0x98FC + g_cpu.X) & 0xFFFF)); "
        r"nes_instruction_boundary(0x98F9, 4); "
        r"nes_instruction_boundary(0x98FA, 4); "
        r"nes_instruction_boundary(0x98FB, 6); "
        r"{ g_cpu.S++; uint8_t _rts_lo = g_ram[0x100 + g_cpu.S]; g_cpu.S++; uint8_t _rts_hi = g_ram[0x100 + g_cpu.S]; g_rts_target = (uint16_t)(((uint16_t)_rts_hi << 8) | _rts_lo); } "
        r"} "
        "\n#ifdef RECOMP_STACK_TRACKING\n"
        "    recomp_stack_pop();\n"
        "#endif\n"
        r"    return; }"
    )
    if "void func_98D2_b17(void) {" in content:
        parts = re.split(r"(?m)^(?=(?:static )?void func_)", content)
        rebuilt = [parts[0]]
        for fn in parts[1:]:
            if fn.startswith("void func_98D2_b17(void) {") and (
                "nes_dispatch_indirect_continuation(_jt, 17, 0x98EF)" not in fn
                or "g_rts_target" not in fn
            ):
                fn, n = re.subn(pat, repl, fn, count=1)
                stats["rev1_b17_98e7_applied"] += n
            rebuilt.append(fn)
        content = "".join(rebuilt)
    return content


def patch_decls_header(decls_path: str, stats: dict) -> None:
    with open(decls_path, "r") as fp:
        content = fp.read()
    orig = content
    if '#include "kirby_wide_actors.h"' not in content:
        old_inc = '#include "nes_runtime.h"\n'
        new_inc = '#include "nes_runtime.h"\n#include "kirby_wide_actors.h"\n'
        if old_inc in content:
            content = content.replace(old_inc, new_inc, 1)
            stats["decls_applied"] += 1
    if '#include "kirby_ability_colors.h"' not in content:
        old_inc = '#include "nes_runtime.h"\n'
        new_inc = '#include "nes_runtime.h"\n#include "kirby_ability_colors.h"\n'
        if old_inc in content:
            content = content.replace(old_inc, new_inc, 1)
            stats["decls_applied"] += 1
    if content != orig:
        with open(decls_path, "w") as fp:
            fp.write(content)


def patch_spatial_sfx_dispatch(disp_path: str, stats: dict) -> None:
    with open(disp_path, "r") as fp:
        content = fp.read()
    orig = content

    if '#include "kirby_spatial_sfx.h"' not in content:
        old_inc = '#include "nes_runtime.h"\n'
        new_inc = '#include "nes_runtime.h"\n#include "kirby_spatial_sfx.h"\n'
        if old_inc in content:
            content = content.replace(old_inc, new_inc, 1)
            stats["sfx_applied"] += 1

    replacements = [
        (
            "        case 0x8028: func_8028_b14(); return 1;",
            "        case 0x8028: kirby_spatial_sfx_pre_alloc(); func_8028_b14(); kirby_spatial_sfx_post_alloc(); return 1;",
        ),
        (
            "        case 0x80CC: func_80CC_b14(); return 1;",
            "        case 0x80CC: kirby_spatial_sfx_on_slot_init(g_cpu.X); func_80CC_b14(); return 1;",
        ),
        (
            "        case 0x8153: func_8153_b14(); return 1;",
            "        case 0x8153: func_8153_b14(); kirby_spatial_sfx_post_tick(); return 1;",
        ),
        (
            "        case 0xCCE5: func_CCE5(); return 1;",
            "        case 0xCCE5: kirby_spatial_sfx_on_entity_loop_enter(); func_CCE5(); kirby_spatial_sfx_on_entity_loop_exit(); return 1;",
        ),
    ]
    for old, new in replacements:
        if new not in content and old in content:
            content = content.replace(old, new, 1)
            stats["sfx_applied"] += 1

    if content != orig:
        with open(disp_path, "w") as fp:
            fp.write(content)


def _verify_bank20_unbalanced_stack_fixed(b20_text: str) -> bool:
    """Return True iff PRG0 ($8FA0) or Rev 1 ($9A43) bank20 stack fix is present with no unpatched sites."""
    prg0_fixed = (
        "/* $8FA0: B0 */ nes_instruction_boundary(0x8FA0, 2); "
        "if (g_cpu.C) { g_cpu.S++; maybe_trigger_vblank(1); goto label_8FC5; }"
        in b20_text
    )
    rev1_fixed = (
        "/* $9A43: B0 */ nes_instruction_boundary(0x9A43, 2); "
        "if (g_cpu.C) { g_cpu.S++; maybe_trigger_vblank(1); goto label_9A68; }"
        in b20_text
    )
    unpatched = (
        "/* $8FA0: B0 */ nes_instruction_boundary(0x8FA0, 2); "
        "if (g_cpu.C) { maybe_trigger_vblank(1); goto label_8FC5; }"
        in b20_text
        or "/* $9A43: B0 */ nes_instruction_boundary(0x9A43, 2); "
        "if (g_cpu.C) { maybe_trigger_vblank(1); goto label_9A68; }"
        in b20_text
    )
    return (prg0_fixed or rev1_fixed) and not unpatched


def verify_all_present(gen_dir: str) -> list:
    """Verify every required hook is present in gen_dir (returns list of missing descriptions)."""
    missing = []

    bank16_files = sorted(glob.glob(os.path.join(gen_dir, "kirby_full_bank16*.c")))
    bank17_files = sorted(glob.glob(os.path.join(gen_dir, "kirby_full_bank17*.c")))
    bank20_files = sorted(glob.glob(os.path.join(gen_dir, "kirby_full_bank20*.c")))
    bank28_files = sorted(glob.glob(os.path.join(gen_dir, "kirby_full_bank28*.c")))
    bank31_files = sorted(glob.glob(os.path.join(gen_dir, "kirby_full_bank31*.c")))
    disp_path = os.path.join(gen_dir, "kirby_dispatch.c")
    decls_path = os.path.join(gen_dir, "kirby_full_decls.h")

    if not bank31_files or not bank28_files or not bank20_files or not bank17_files or not bank16_files or not os.path.isfile(disp_path) or not os.path.isfile(decls_path):
        return [f"Missing generated C sources in '{gen_dir}' (run 'make generate' first)"]

    def _read_text(path: str) -> str:
        with open(path, "r") as fp:
            return fp.read()

    b16_text = "\n".join(_read_text(f) for f in bank16_files)
    b17_text = "\n".join(_read_text(f) for f in bank17_files)
    b20_text = "\n".join(_read_text(f) for f in bank20_files)
    b28_text = "\n".join(_read_text(f) for f in bank28_files)
    b31_text = "\n".join(_read_text(f) for f in bank31_files)
    disp_text = _read_text(disp_path)
    decls_text = _read_text(decls_path)

    checks = [
        ("WideActors header include in kirby_full_decls.h", '#include "kirby_wide_actors.h"' in decls_text),
        ("WideActors metasprite shadow (g_ws_shadow_x16)", b31_text.count("g_ws_shadow_x16[") >= 30),
        ("WideActors metasprite shadow (g_ws_shadow_0300_x16)", b31_text.count("g_ws_shadow_0300_x16[") >= 30),
        ("WideActors metasprite render flag (g_wide_actors_render_enabled)",
         b31_text.count("if (g_wide_actors_render_enabled)") >= 60
         and b31_text.count("kirby_wide_actors_get_render_pad_px()") >= 60),
        ("WideActors metasprite local goto (goto label_DAE7)", "goto label_DAE7;" in b31_text),
        ("WideActors func_DCEC metasprite shadow (DD14/DD66)",
         "nes_instruction_boundary(0xDD14, 2);\n        int pad_px = kirby_wide_actors_get_render_pad_px();" in b31_text
         and "nes_instruction_boundary(0xDD66, 2);\n        int pad_px = kirby_wide_actors_get_render_pad_px();" in b31_text),
        ("WideActors func_DCEC metasprite local goto (goto label_DD4A/DD9C)",
         "goto label_DD4A;" in b31_text and "goto label_DD9C;" in b31_text),
        ("WideActors D9C8/D9Dx selective culling (kirby_wide_actors_get_cull_bounds)",
         b31_text.count("kirby_wide_actors_get_cull_bounds(g_cpu.X, &_wa_min_x, &_wa_max_x)") >= 9
         and "sx16 < -40 - pad_px || sx16 > 295 + pad_px" not in b31_text),
        ("WideActors bank17 Warp Star bounds (func_85C5_b17)",
         "int is_ws = (nes_read((0x6128 + g_cpu.X) & 0xFFFF) == 0x06);" in b17_text
         and "int max_dx = is_ws ? (255 + pad_px) : (295 + pad_px);" in b17_text
         and "dx < -40 - pad_px || dx > 295 + pad_px" not in b17_text),
        ("WideActors bank17 Warp Star despawn lock clear (label_A0AD)",
         b17_text.count("kirby_wide_actors_on_warpstar_despawn(nes_read(0x6E));") >= 2
         and re.search(r"label_A0AD:;\n[ \t]*/\*\s*\$A0AD:\s*A9\s*\*/\s*nes_instruction_boundary\(0xA0AD,\s*2\);\s*g_cpu\.A = 0x23;", b17_text) is None),
        ("WideActors bank28 hub door culling (label_8162)",
         b28_text.count("sx16 < -128 - pad_px || sx16 > right_max") >= 15),
        ("WideActors streaming edge hook (label_E9B5)", "kirby_wide_actors_stream_wide_edge(" in b31_text),
        ("WideActors legacy label_E902 room init hook removed",
         re.search(r"label_E902:;[^\n]*\n[^\n]*\$E902[^\n]*\n\s*if \(g_wide_actors_enabled\)", b31_text) is None),
        ("WideActors room init hook at label_E93F",
         b31_text.count("kirby_wide_actors_hook_room_init();") >= 15
         and re.search(r"label_E93F:;\n\s*if \(g_wide_actors_enabled\) \{\n\s*kirby_wide_actors_hook_room_init\(\);\n\s*\}", b31_text) is not None),
        ("WideActors room load hook at label_E6AE",
         b31_text.count("kirby_wide_actors_on_room_load();") >= 15),
        ("WideActors native spawn filter (label_E9BB)", "kirby_wide_actors_allow_native_spawn()" in b31_text),
        ("WideActors native spawn commit hook ($EA56)",
         b31_text.count("kirby_wide_actors_on_native_spawn_committed(g_cpu.A);") >= 10),
        ("Warp Star native dispatch 0xA043 (game.toml bank17)", "case 0xA043: func_A043_b17();" in disp_text),
        ("Warp Star native dispatch 0x859F (game.toml bank17)", "case 0x859F: func_859F_b17();" in disp_text),
        ("Spatial SFX header include", '#include "kirby_spatial_sfx.h"' in disp_text),
        ("Spatial SFX alloc hook (0x8028)", "kirby_spatial_sfx_pre_alloc();" in disp_text),
        ("Spatial SFX slot init hook (0x80CC)", "kirby_spatial_sfx_on_slot_init(g_cpu.X);" in disp_text),
        ("Spatial SFX post-tick hook (0x8153)", "kirby_spatial_sfx_post_tick();" in disp_text),
        ("Spatial SFX entity loop hook (0xCCE5)", "kirby_spatial_sfx_on_entity_loop_enter();" in disp_text),
        ("Jump Assist state transition hook (func_ACEE_b16)", "kirby_jump_assist_on_state_transition(&g_cpu.X);" in b16_text),
        ("Jump Buffer native hook (func_AAE8_b16)", "kirby_jump_assist_consume_jump_buffer()" in b16_text),
        ("HoverButton inflate hook (func_AB06_b16_body)", "kirby_jump_assist_eval_inflate_input(&g_cpu.A);" in b16_text),
        ("HoverButton flap mask hook (label_A88F)", "label_A88F:;\n    /* $A88F: 29 */ nes_instruction_boundary(0xA88F, 2); { extern int g_mmc3_win_bank8k[4]; extern uint8_t kirby_jump_assist_hover_flap_mask(void);" in b16_text),
        ("HoverButton flap mask hook (label_A9F9)", "label_A9F9:;\n    /* $A9F9: 29 */ nes_instruction_boundary(0xA9F9, 2); { extern int g_mmc3_win_bank8k[4]; extern uint8_t kirby_jump_assist_hover_flap_mask(void);" in b16_text),
        ("Jump Assist entity loop hook (func_CCE5_body)", "kirby_jump_assist_on_entity_loop_enter();" in b31_text),
        ("Jump Assist post-script hook (func_CD24_body)", "kirby_jump_assist_post_script()" in b31_text),
        ("Ability Colors header include in kirby_full_decls.h", '#include "kirby_ability_colors.h"' in decls_text),
        ("Ability Colors OAM clear hook (label_DE09)", b31_text.count("kirby_ability_colors_clear_shadow(g_sram[0x603D - 0x6000] & 1);") >= 2),
        ("Ability Colors dual-OAM clear hook (label_DE2F)", b31_text.count("kirby_ability_colors_reset_masks();") >= 1),
        ("Ability Colors entity draw hook (label_CD63)", b31_text.count("kirby_ability_colors_mark_oam_range(g_sram[0x603D - 0x6000] & 1, _ac_ent, _ac_draw, _ac_68, g_ram[0x68], _ac_69, g_ram[0x69]);") >= 22),
        ("Ability Colors no stale g_ram[0x603D] OOB reads", "g_ram[0x603D]" not in b31_text),
        ("ROM stability bank20 unbalanced stack fix (label_8FA0 PRG0 / label_9A43 Rev 1)",
         _verify_bank20_unbalanced_stack_fixed(b20_text)),
        ("ROM stability bank28 attack-table bounds guard (label_A03A)",
         b28_text.count("if (g_cpu.X >= 15) { goto label_A045; }") >= 2),
        ("Ability Retention bank16 damage hook (label_BE2D)",
         b16_text.count("kirby_ability_retention_should_keep_on_damage()") >= 3),
    ]
    if "void func_98D2_b17(void) {" in b17_text:
        m98d2 = re.search(r"void func_98D2_b17\(void\) \{.*?\n\}", b17_text, re.S)
        checks.append((
            "Rev 1 bank17 $98E7 indirect continuation + $98FB RTS pop (func_98D2_b17)",
            m98d2 is not None
            and "nes_dispatch_indirect_continuation(_jt, 17, 0x98EF)" in m98d2.group(0)
            and "g_rts_target" in m98d2.group(0),
        ))
    for desc, ok in checks:
        if not ok:
            missing.append(desc)
    return missing


def main() -> int:
    parser = argparse.ArgumentParser(description="Idempotently patch NESRecomp-generated Kirby C sources.")
    parser.add_argument("--dir", default="generated", help="Path to generated/ directory (default: generated)")
    parser.add_argument("-q", "--quiet", action="store_true", help="Suppress output when already patched")
    args = parser.parse_args()

    gen_dir = args.dir
    disp_path = os.path.join(gen_dir, "kirby_dispatch.c")
    decls_path = os.path.join(gen_dir, "kirby_full_decls.h")
    if not os.path.isfile(disp_path) or not os.path.isfile(decls_path):
        print(f"[Patches] Generated sources not found in '{gen_dir}'. Run 'make generate' first.", file=sys.stderr)
        return 1

    stats = {
        "decls_applied": 0,
        "metasprites_applied": 0,
        "tail_gotos_applied": 0,
        "cull_d9c8_applied": 0,
        "cull_d9dx_applied": 0,
        "b17_85c5_applied": 0,
        "b17_a0ad_applied": 0,
        "b28_8162_applied": 0,
        "stream_applied": 0,
        "room_init_removed": 0,
        "room_init_applied": 0,
        "room_load_applied": 0,
        "e9bb_applied": 0,
        "ea56_applied": 0,
        "sfx_applied": 0,
        "ja_acee_applied": 0,
        "ja_aae8_applied": 0,
        "ja_ab06_applied": 0,
        "ja_a88f_applied": 0,
        "ja_a9f9_applied": 0,
        "ja_cce5_applied": 0,
        "ja_cd91_applied": 0,
        "ac_de09_applied": 0,
        "ac_de2f_applied": 0,
        "ac_cd63_applied": 0,
        "ar_be2d_applied": 0,
        "rom_8fa0_applied": 0,
        "rom_a03a_applied": 0,
        "rev1_b17_98e7_applied": 0,
    }

    target_files = sorted(
        glob.glob(os.path.join(gen_dir, "kirby_full_bank16*.c"))
        + glob.glob(os.path.join(gen_dir, "kirby_full_bank17*.c"))
        + glob.glob(os.path.join(gen_dir, "kirby_full_bank20*.c"))
        + glob.glob(os.path.join(gen_dir, "kirby_full_bank28*.c"))
        + glob.glob(os.path.join(gen_dir, "kirby_full_bank31*.c"))
    )

    files_modified = 0
    for fpath in target_files:
        with open(fpath, "r") as fp:
            content = fp.read()
        orig = content
        base = os.path.basename(fpath)
        if "bank17" in base:
            content = patch_rev1_bank17_continuation(content, stats)
        if "bank17" in base or "bank28" in base or "bank31" in base:
            content = patch_wide_actors_file(content, stats)
        if "bank16" in base or "bank31" in base:
            content = patch_jump_assist_file(content, stats)
        if "bank16" in base:
            content = patch_ability_retention_file(content, stats)
        if "bank31" in base:
            content = patch_ability_colors_file(content, stats)
        if "bank20" in base or "bank28" in base:
            content = patch_rom_stability_file(content, stats)
        if content != orig:
            with open(fpath, "w") as fp:
                fp.write(content)
            files_modified += 1

    patch_decls_header(decls_path, stats)
    patch_spatial_sfx_dispatch(disp_path, stats)

    total_applied = sum(stats.values())
    missing = verify_all_present(gen_dir)
    if missing:
        print("[Patches] ERROR: Required hooks missing after patching:", file=sys.stderr)
        for item in missing:
            print(f"  - {item}", file=sys.stderr)
        return 1

    if total_applied > 0:
        print(
            f"[Patches] Applied {total_applied} hook(s) across {files_modified} bank file(s) + dispatch "
            f"(wide-actors: meta={stats['metasprites_applied']}, goto={stats['tail_gotos_applied']}, "
            f"cull={stats['cull_d9c8_applied']}+{stats['cull_d9dx_applied']}, b17={stats['b17_85c5_applied']}+{stats['b17_a0ad_applied']}+{stats['rev1_b17_98e7_applied']}, b28={stats['b28_8162_applied']}, "
            f"stream={stats['stream_applied']}, room_rm={stats['room_init_removed']}, "
            f"room_e93f={stats['room_init_applied']}, room_load={stats['room_load_applied']}, "
            f"e9bb={stats['e9bb_applied']}, ea56={stats['ea56_applied']}; "
            f"spatial-sfx={stats['sfx_applied']}; "
            f"jump-assist={stats['ja_acee_applied']}+{stats['ja_aae8_applied']}+{stats['ja_ab06_applied']}+{stats['ja_a88f_applied']}+{stats['ja_a9f9_applied']}+{stats['ja_cce5_applied']}+{stats['ja_cd91_applied']}; "
            f"ability-colors={stats['ac_de09_applied']}+{stats['ac_de2f_applied']}+{stats['ac_cd63_applied']}; "
            f"ability-retention={stats['ar_be2d_applied']}; "
            f"rom-stability={stats['rom_8fa0_applied']}+{stats['rom_a03a_applied']})"
        )
    elif not args.quiet:
        print("[Patches] All generated/ enhancement hooks are already applied and verified.")

    return 0


if __name__ == "__main__":
    sys.exit(main())
