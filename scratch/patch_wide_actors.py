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

    if content != orig:
        with open(f, "w") as fp:
            fp.write(content)

print(f"Metasprites patched: {meta_patched}")
print(f"Cullings patched: {cull_patched}")
print(f"D9Dx cullings patched: {d9dx_patched}")
print(f"Bank17 85C5 patched: {b17_85c5_patched}")
print(f"Streaming hooks patched: {stream_patched}")
print(f"Room init hooks patched: {room_init_patched}")
print(f"Native spawn filter patched: {e9bb_patched}")
