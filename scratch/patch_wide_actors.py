import glob, re

targets = {
    "DAB1": ("label_DADF", "0x0203", "g_ws_shadow_x16", 1),
    "DB03": ("label_DB31", "0x0303", "g_ws_shadow_0300_x16", 1),
    "DB75": ("label_DBB0", "0x0203", "g_ws_shadow_x16", 1),
    "DBDF": ("label_DC1A", "0x0303", "g_ws_shadow_0300_x16", 2),
    "DC51": ("label_DC85", "0x0203", "g_ws_shadow_x16", 1),
    "DCA9": ("label_DCDD", "0x0303", "g_ws_shadow_0300_x16", 1),
}

files = sorted(
    glob.glob("generated/kirby_full_bank31_part*.c")
    + glob.glob("generated/kirby_full_bank17_part*.c")
)
meta_patched = 0
cull_patched = 0
d9dx_patched = 0
b17_85c5_patched = 0
b17_a043_patched = 0
b17_859f_patched = 0
stream_patched = 0
room_init_patched = 0
e9bb_patched = 0

for f in files:
    with open(f, "r") as fp:
        content = fp.read()
    orig = content

    # Patch metasprites
    for tag, (tgt_lbl, mem, shadow, vb) in targets.items():
        pattern = (
            r"(label_" + tag + r":;\n)"
            r"([ \t]*/\*\s*\$" + tag + r": D0 \*/\s*nes_instruction_boundary\(0x" + tag + r",\s*2\);\s*if\s*\(!g_cpu\.Z\)\s*\{\s*maybe_trigger_vblank\(" + str(vb) + r"\);\s*goto\s*" + tgt_lbl + r";\s*\})"
        )
        def repl(m, tag=tag, tgt_lbl=tgt_lbl, mem=mem, shadow=shadow, vb=vb):
            global meta_patched
            meta_patched += 1
            indent = "    "
            return (
                f"{m.group(1)}"
                f"{indent}if (g_wide_actors_enabled) {{\n"
                f"{indent}    nes_instruction_boundary(0x{tag}, 2);\n"
                f"{indent}    int pad_px = kirby_wide_actors_get_pad_px();\n"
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

    # Update culling limits if already patched:
    content = content.replace("sx16 < -16 - pad_px || sx16 > 271 + pad_px",
                              "sx16 < -40 - pad_px || sx16 > 295 + pad_px")

    # Patch culling at 0xD9C8
    cull_pattern = (
        r"(/\*\s*\$D9C8: 85 \*/\s*nes_instruction_boundary\(0xD9C8,\s*3\);\s*nes_write\(0x6B,\s*g_cpu\.A\);)"
    )
    def cull_repl(m):
        global cull_patched
        cull_patched += 1
        indent = "    "
        return (
            f"{m.group(1)}\n"
            f"{indent}if (g_wide_actors_enabled) {{\n"
            f"{indent}    int pad_px = kirby_wide_actors_get_pad_px();\n"
            f"{indent}    int16_t sx16 = (int16_t)(((uint16_t)nes_read(0x6B) << 8) | nes_read(0x6A));\n"
            f"{indent}    if (sx16 < -40 - pad_px || sx16 > 295 + pad_px) {{\n"
            f"{indent}        maybe_trigger_vblank(2);\n"
            f"{indent}        goto label_DA01;\n"
            f"{indent}    }} else {{\n"
            f"{indent}        maybe_trigger_vblank(1);\n"
            f"{indent}        goto label_D9E0;\n"
            f"{indent}    }}\n"
            f"{indent}}}"
        )
    pos = 0
    new_parts = []
    for m in re.finditer(cull_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end():m.end()+100]
        if "if (g_wide_actors_enabled)" not in after:
            new_parts.append(cull_repl(m))
        else:
            new_parts.append(m.group(1))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # Patch remaining bank31 D9xx culling entrypoints (D9D0, D9D2, D9D4, D9D8, D9DA, D9DC)
    d9dx_pattern = (
        r"(void func_D9D[0248AC]\(void\) \{\n"
        r"(?:#ifdef RECOMP_STACK_TRACKING\n"
        r"    recomp_stack_push\(\"func_D9D[0248AC]\"\);\n"
        r"#endif\n)?"
        r"label_D9D[0248AC]:;)"
    )
    def d9dx_repl(m):
        global d9dx_patched
        d9dx_patched += 1
        indent = "    "
        return (
            f"{m.group(1)}\n"
            f"{indent}if (g_wide_actors_enabled) {{\n"
            f"{indent}    int pad_px = kirby_wide_actors_get_pad_px();\n"
            f"{indent}    int16_t sx16 = (int16_t)(((uint16_t)nes_read(0x6B) << 8) | nes_read(0x6A));\n"
            f"{indent}    if (sx16 < -40 - pad_px || sx16 > 295 + pad_px) {{\n"
            f"{indent}        maybe_trigger_vblank(2);\n"
            f"{indent}        goto label_DA01;\n"
            f"{indent}    }} else {{\n"
            f"{indent}        maybe_trigger_vblank(1);\n"
            f"{indent}        goto label_D9E0;\n"
            f"{indent}    }}\n"
            f"{indent}}}"
        )
    pos = 0
    new_parts = []
    for m in re.finditer(d9dx_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end():m.end()+150]
        if "if (g_wide_actors_enabled)" not in after:
            new_parts.append(d9dx_repl(m))
        else:
            new_parts.append(m.group(1))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # Patch Warp Star / bank17 bounds check in func_85C5_b17 right after label_85C9 X load
    b17_85c5_pattern = (
        r"(label_85C9:;\n"
        r"[ \t]*/\*\s*\$85C9:\s*A6\s*\*/\s*nes_instruction_boundary\(0x85C9,\s*3\);\s*g_cpu\.X = nes_read\(0x6E\);\s*FLAG_NZ\(g_cpu\.X\);)"
    )
    def b17_85c5_repl(m):
        global b17_85c5_patched
        b17_85c5_patched += 1
        indent = "    "
        return (
            f"{m.group(1)}\n"
            f"{indent}if (g_wide_actors_enabled) {{\n"
            f"{indent}    int pad_px = kirby_wide_actors_get_pad_px();\n"
            f"{indent}    uint16_t ax = ((uint16_t)nes_read((0x6086 + g_cpu.X) & 0xFFFF) << 8) | nes_read((0x6074 + g_cpu.X) & 0xFFFF);\n"
            f"{indent}    uint16_t cam_x = ((uint16_t)nes_read(0xDE) << 8) | nes_read(0xDD);\n"
            f"{indent}    int32_t dx = (int32_t)(int16_t)(ax - cam_x);\n"
            f"{indent}    if (dx < -40 - pad_px || dx > 295 + pad_px) {{\n"
            f"{indent}        goto label_860C;\n"
            f"{indent}    }} else {{\n"
            f"{indent}        goto label_85EF;\n"
            f"{indent}    }}\n"
            f"{indent}}}"
        )
    pos = 0
    new_parts = []
    for m in re.finditer(b17_85c5_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end():m.end()+150]
        if "if (g_wide_actors_enabled)" not in after:
            new_parts.append(b17_85c5_repl(m))
        else:
            new_parts.append(m.group(1))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # Patch streaming 2nd pass before label_E9B5
    stream_pattern = r"((\n)[ \t]*(label_E9B5:;))"
    def stream_repl(m):
        global stream_patched
        stream_patched += 1
        return (
            f"{m.group(2)}    if (g_wide_actors_enabled) {{\n"
            f"        int scrolling_right = ((int8_t)(nes_read(0xDD) - nes_read(0x057B)) >= 0);\n"
            f"        kirby_wide_actors_stream_wide_edge(scrolling_right);\n"
            f"    }}\n"
            f"    {m.group(3)}"
        )
    pos = 0
    new_parts = []
    for m in re.finditer(stream_pattern, content):
        new_parts.append(content[pos:m.start()])
        before = content[max(0, m.start()-150):m.start()]
        if "kirby_wide_actors_stream_wide_edge" not in before:
            new_parts.append(stream_repl(m))
        else:
            new_parts.append(m.group(1))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # Patch room init at label_E902
    room_init_pattern = r"(label_E902:;\n[ \t]*/\*\s*\$E902:\s*85\s*\*/\s*nes_instruction_boundary\(0xE902,\s*3\);\s*nes_write\(0x00,\s*g_cpu\.A\);)"
    def room_init_repl(m):
        global room_init_patched
        room_init_patched += 1
        return (
            f"{m.group(1)}\n"
            f"    if (g_wide_actors_enabled) {{\n"
            f"        kirby_wide_actors_hook_room_init();\n"
            f"    }}"
        )
    pos = 0
    new_parts = []
    for m in re.finditer(room_init_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end():m.end()+100]
        if "kirby_wide_actors_hook_room_init" not in after:
            new_parts.append(room_init_repl(m))
        else:
            new_parts.append(m.group(1))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # Patch native spawn filter at label_E9BB
    e9bb_pattern = r"(label_E9BB:;\n)([ \t]*/\*\s*\$E9BB:\s*84\s*\*/\s*nes_instruction_boundary\(0xE9BB,\s*3\);\s*nes_write\(0x03,\s*g_cpu\.Y\);)"
    def e9bb_repl(m):
        global e9bb_patched
        e9bb_patched += 1
        return (
            f"{m.group(1)}"
            f"    if (g_wide_actors_enabled && !kirby_wide_actors_allow_native_spawn()) {{\n"
            f"        nes_instruction_boundary(0xEA86, 6);\n"
            f"        {{ g_cpu.S++; uint8_t _rts_lo = g_ram[0x100 + g_cpu.S]; g_cpu.S++; uint8_t _rts_hi = g_ram[0x100 + g_cpu.S]; g_rts_target = (uint16_t)(((uint16_t)_rts_hi << 8) | _rts_lo); }}\n"
            f"#ifdef RECOMP_STACK_TRACKING\n"
            f"        recomp_stack_pop();\n"
            f"#endif\n"
            f"        return;\n"
            f"    }}\n"
            f"    {m.group(2)}"
        )
    pos = 0
    new_parts = []
    for m in re.finditer(e9bb_pattern, content):
        new_parts.append(content[pos:m.start()])
        after = content[m.end():m.end()+150]
        if "kirby_wide_actors_allow_native_spawn" not in after:
            new_parts.append(e9bb_repl(m))
        else:
            new_parts.append(m.group(0))
        pos = m.end()
    new_parts.append(content[pos:])
    content = "".join(new_parts)

    # Ensure $A043 (Warp Star culling+init entrypoint) and $859F (VM culling helper) in bank17 are natively dispatched
    if f.endswith("kirby_full_bank17_part00.c"):
        if "void func_A043_b17(void)" not in content:
            a044_sig = (
                "void func_A044_b17(void) {\n"
                "#ifdef RECOMP_STACK_TRACKING\n"
                "    recomp_stack_push(\"func_A044_b17\");\n"
                "#endif\n"
                "label_A044:;"
            )
            a043_body = (
                "static void func_A043_b17_body(int _entry) {\n"
                "    switch (_entry) {\n"
                "        case 0: goto label_A043;\n"
                "        case 1: goto label_A044;\n"
                "    }\n"
                "label_A043:;\n"
                "    /* $A043: 20 */ nes_instruction_boundary(0xA043, 6); { uint8_t _cbs = g_cpu.S; uint64_t _irq_epoch = runtime_get_interrupt_epoch(); g_rti_target = 0; g_rti_source = 0; g_rti_bank = -1; uint16_t _rp = 0xA045; g_ram[0x100 + g_cpu.S] = (uint8_t)(_rp >> 8); g_cpu.S--; g_ram[0x100 + g_cpu.S] = (uint8_t)_rp; g_cpu.S--; if (!nes_dispatch_call(0x85C5, 17)) g_cpu.S += 2;\n"
                "if (!nes_jsr_stack_ok_after_call(_cbs, _irq_epoch)) {\n"
                "#ifdef RECOMP_STACK_TRACKING\n"
                "    bail_trace(0xA043, _cbs);\n"
                "    recomp_stack_pop();\n"
                "#endif\n"
                "    return; } }\n"
                "    goto label_A046;\n"
                "label_A044:;"
            )
            if a044_sig in content:
                content = content.replace(a044_sig, a043_body, 1)
                wrapper = (
                    "\nvoid func_A043_b17(void) {\n"
                    "#ifdef RECOMP_STACK_TRACKING\n"
                    "    recomp_stack_push(\"func_A043_b17\");\n"
                    "#endif\n"
                    "    func_A043_b17_body(0);\n"
                    "#ifdef RECOMP_STACK_TRACKING\n"
                    "    recomp_stack_pop();\n"
                    "#endif\n"
                    "}\n\n"
                    "void func_A044_b17(void) {\n"
                    "#ifdef RECOMP_STACK_TRACKING\n"
                    "    recomp_stack_push(\"func_A044_b17\");\n"
                    "#endif\n"
                    "    func_A043_b17_body(1);\n"
                    "#ifdef RECOMP_STACK_TRACKING\n"
                    "    recomp_stack_pop();\n"
                    "#endif\n"
                    "}\n"
                )
                marker = "void func_A5C5_b17(void) {"
                content = content.replace(marker, wrapper + "\n" + marker, 1)
                b17_a043_patched += 1

        if "void func_859F_b17(void)" not in content:
            func_859f = (
                "\nvoid func_859F_b17(void) {\n"
                "#ifdef RECOMP_STACK_TRACKING\n"
                "    recomp_stack_push(\"func_859F_b17\");\n"
                "#endif\n"
                "label_859F:;\n"
                "    /* $859F: A0 */ nes_instruction_boundary(0x859F, 2); g_cpu.Y = 0x01; FLAG_NZ(g_cpu.Y);\n"
                "label_85A1:;\n"
                "    /* $85A1: B1 */ nes_instruction_boundary(0x85A1, 5); g_cpu.A = nes_read((nes_read16zp(0x1E) + g_cpu.Y) & 0xFFFF); FLAG_NZ(g_cpu.A);\n"
                "label_85A3:;\n"
                "    /* $85A3: AA */ nes_instruction_boundary(0x85A3, 2); g_cpu.X = g_cpu.A; FLAG_NZ(g_cpu.X);\n"
                "label_85A4:;\n"
                "    /* $85A4: C8 */ nes_instruction_boundary(0x85A4, 2); g_cpu.Y = (g_cpu.Y+1)&0xFF; FLAG_NZ(g_cpu.Y);\n"
                "label_85A5:;\n"
                "    /* $85A5: B1 */ nes_instruction_boundary(0x85A5, 5); g_cpu.A = nes_read((nes_read16zp(0x1E) + g_cpu.Y) & 0xFFFF); FLAG_NZ(g_cpu.A);\n"
                "label_85A7:;\n"
                "    /* $85A7: A8 */ nes_instruction_boundary(0x85A7, 2); g_cpu.Y = g_cpu.A; FLAG_NZ(g_cpu.Y);\n"
                "label_85A8:;\n"
                "    /* $85A8: 20 */ nes_instruction_boundary(0x85A8, 6); { uint8_t _cbs = g_cpu.S; uint64_t _irq_epoch = runtime_get_interrupt_epoch(); g_rti_target = 0; g_rti_source = 0; g_rti_bank = -1; uint16_t _rp = 0x85AA; g_ram[0x100 + g_cpu.S] = (uint8_t)(_rp >> 8); g_cpu.S--; g_ram[0x100 + g_cpu.S] = (uint8_t)_rp; g_cpu.S--; if (!nes_dispatch_call(0x85B0, 17)) g_cpu.S += 2;\n"
                "if (!nes_jsr_stack_ok_after_call(_cbs, _irq_epoch)) {\n"
                "#ifdef RECOMP_STACK_TRACKING\n"
                "    bail_trace(0x85A8, _cbs);\n"
                "    recomp_stack_pop();\n"
                "#endif\n"
                "    return; } }\n"
                "label_85AB:;\n"
                "    /* $85AB: A0 */ nes_instruction_boundary(0x85AB, 2); g_cpu.Y = 0x02; FLAG_NZ(g_cpu.Y);\n"
                "label_85AD:;\n"
                "    /* $85AD: 4C */ nes_instruction_boundary(0x85AD, 3); nes_cpu_instruction_boundary(0x8C9D, 2); call_by_address_tail(0x8C9D, 17); return;\n"
                "}\n"
            )
            marker = "void func_85B0_b17(void) {"
            content = content.replace(marker, func_859f + "\n" + marker, 1)
            b17_859f_patched += 1

    if content != orig:
        with open(f, "w") as fp:
            fp.write(content)

# Register missing bank17 dispatch entries cleanly in kirby_full_decls.h and kirby_dispatch.c
decls_path = "generated/kirby_full_decls.h"
with open(decls_path, "r") as fp:
    d_txt = fp.read()
d_orig = d_txt
if "void func_A043_b17(void);" not in d_txt:
    d_txt = d_txt.replace("void func_A044_b17(void);", "void func_A043_b17(void);\nvoid func_A044_b17(void);", 1)
if "void func_859F_b17(void);" not in d_txt:
    d_txt = d_txt.replace("void func_85AD_b17(void);", "void func_859F_b17(void);\nvoid func_85AD_b17(void);", 1)
if d_txt != d_orig:
    with open(decls_path, "w") as fp:
        fp.write(d_txt)

disp_path = "generated/kirby_dispatch.c"
with open(disp_path, "r") as fp:
    dp_txt = fp.read()
dp_orig = dp_txt
if "void func_A043_b17(void);" not in dp_txt:
    dp_txt = dp_txt.replace("void func_A044_b17(void);", "void func_A043_b17(void);\nvoid func_A044_b17(void);", 1)
if "void func_859F_b17(void);" not in dp_txt:
    dp_txt = dp_txt.replace("void func_85AD_b17(void);", "void func_859F_b17(void);\nvoid func_85AD_b17(void);", 1)
if "case 0xA043: func_A043_b17(); return 1;" not in dp_txt:
    dp_txt = dp_txt.replace("        case 0xA044: func_A044_b17(); return 1;",
                            "        case 0xA043: func_A043_b17(); return 1;\n        case 0xA044: func_A044_b17(); return 1;", 1)
if "case 0x859F: func_859F_b17(); return 1;" not in dp_txt:
    dp_txt = dp_txt.replace("        case 0x85AD: func_85AD_b17(); return 1;",
                            "        case 0x859F: func_859F_b17(); return 1;\n        case 0x85AD: func_85AD_b17(); return 1;", 1)
if dp_txt != dp_orig:
    with open(disp_path, "w") as fp:
        fp.write(dp_txt)

print(f"Metasprites patched: {meta_patched}")
print(f"Cullings patched: {cull_patched}")
print(f"D9Dx cullings patched: {d9dx_patched}")
print(f"Bank17 85C5 patched: {b17_85c5_patched}")
print(f"Bank17 A043 dispatched: {b17_a043_patched}")
print(f"Bank17 859F dispatched: {b17_859f_patched}")
print(f"Streaming hooks patched: {stream_patched}")
print(f"Room init hooks patched: {room_init_patched}")
print(f"Native spawn filter patched: {e9bb_patched}")
