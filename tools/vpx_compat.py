"""Stage a Kiki sidecar for prepared SPIKE 2 ROM tables. Never execute input scripts."""
import argparse
import hashlib
import json
import re
import shutil
import struct
from pathlib import Path

import olefile


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def once(text, pattern, replacement):
    text, n = re.subn(pattern, replacement, text, flags=re.I | re.M)
    require(n == 1, f"Expected one match, found {n} for {pattern}")
    return text


def lookup(table, key, kind):
    require(key in table, f"Unmapped {kind} {key}")
    return table[key]


class Profile:
    """Join source device addresses to the current SPIKE 2 machine inventory."""

    def __init__(self, root, profile):
        require(re.fullmatch(r"[A-Z0-9_]+/\d+\.\d+\.\d+", profile), "Invalid ProfileId")
        folder = root / "kiki/systems/spike2/src/games/spike2" / profile
        cfg = dict(line.split("=", 1) for line in (folder / "profile.conf").read_text().splitlines()
                   if "=" in line and not line.startswith("#"))
        require(cfg["profile_id"] == profile, "Profile folder mismatch")
        self.id = profile
        self.game = cfg["game_dir_name"]
        aliases = (root / "kiki-vpx-plugin/src/game_library/RomSetNames.cpp").read_text()
        stem = re.search(r'\{"' + re.escape(self.game) + r'",\s*"(\w+)",\s*"(\w*)"', aliases)
        major, minor, patch = map(int, cfg["game_version"].split("."))
        self.rom = f"{stem[1]}_{major}{minor:02}{patch or ''}{stem[2]}" if stem else None
        src = (folder / "machine_profile.c").read_text(encoding="utf-8")
        self.switches, self.roles, self.drivers, self.lamps = {}, {}, {}, {}
        self.names, self.eos, self.gi, self.colors = {}, {}, set(), {}
        self.motors, contacts = {}, {}
        self.secondary = bool(re.search(r"\.secondary_display\s*=\s*&", src))
        self.native_motion = bool(re.search(r"\.motor_position_feedback\s*=\s*(?!NULL\b)\w+", src))
        for number, kind, name, board, pin, value in re.findall(
                r'^\s*\{"(\d+)",\s*"\d+-(SW|DR|LP)-\d+",\s*"([^"]+)",\s*(\d+),\s*(\d+),\s*(\w+)',
                src, re.M):
            number = int(number)
            address = (int(board), int(pin))
            if kind == "SW":
                contacts[address] = number
                self.switches[1000 + int(value)] = number
                self.roles[name.lower()] = number
            elif kind == "DR":
                self.drivers[address] = number
                self.names[number] = name.lower()
            elif value == "MACHINE_LAMP_MOTOR":
                continue  # Dedicated motor namespace, independent of lighting.
            else:
                self.lamps[address] = number
                self.colors[number] = name[-2:].upper()
                if value == "MACHINE_LAMP_GI":
                    self.gi.add(number)
        # A serial motor selector can share a board address and a manual
        # number with unrelated coils. Only follow declared switch runs.
        blocks = {(int(slot), int(selector)): int(number) for number, slot, selector in re.findall(
            r'\{"(\d+)",\s*"\d+-MTR-\w+",\s*"[^"]+",\s*(\d+),\s*(\d+),\s*MACHINE_DRIVER_MOTOR\}', src)}
        positions = re.search(r"\.motor_block_positions\s*=\s*(\w+)", src)
        if positions and re.search(r"\.motor_block_switch_targets\s*=\s*1\b", src):
            rows = re.search(r"\b" + positions[1] + r"\[\]\s*=\s*\{(.*?)\n\};", src, re.S)
            require(rows, "Missing motor positions")
            for slot, selector, count, bits in re.findall(
                    r"\.slot\s*=\s*(\d+),\s*\.motor\s*=\s*(\d+),\s*\.position_count\s*=\s*(\d+),"
                    r"\s*\.position_bits\s*=\s*\{([\d, ]+)\},\s*\.go_without_ends\s*=\s*1", rows[1]):
                motor = lookup(blocks, (int(slot), int(selector)), "motor selector")
                ids = [lookup(contacts, (int(slot), int(bit)), "motor switch") for bit in bits.split(",")]
                require(len(ids) == len(set(ids)) == int(count) and motor not in self.motors,
                        "Ambiguous motor positions")
                self.motors[motor] = ids
        for number, name in self.names.items():
            if "flip" in name:
                role = re.sub(r"flip$", "flipper", name)
                self.eos[number] = lookup(self.roles, role + " eos", "EOS")
        require(self.switches and self.drivers and self.lamps, "Incomplete device inventory")
        self.feedback = "stepper_feedback[]" in src and "shield motor" in self.names.values()


def display_link(item):
    """Only retarget complete, fixed-width flasher LINK records, never arbitrary strings."""
    if not re.search(rb"ctrl://(?:vpmu|spike2lcd|unspike)/", item, re.I):
        return None
    offset = 4
    while item[:4] == struct.pack("<I", 20) and offset + 8 <= len(item):
        size, tag = struct.unpack_from("<I4s", item, offset)
        require(4 <= size <= len(item) - offset - 4, "Invalid flasher record")
        if tag == b"LINK" and size == 32:
            value = item[offset+8:offset+36]
            match = re.fullmatch(rb"\x18\0\0\0ctrl://VPMU/display\?id=([01])", value, re.I)
            if match:
                target = b"ctrl://kiki/display?id=" + {b"0": b"1", b"1": b"3"}[match[1]]
                changed = item[:offset+12] + target + item[offset+36:]
                require(not re.search(rb"ctrl://(?:vpmu|spike2lcd|unspike)/", changed, re.I),
                        "Multiple foreign display links")
                return changed, value[4:].decode(), target.decode()
        offset += size + 4
    raise ValueError("Unsupported foreign display link")


def read_table(path, displays=None):
    """Read the effective script and collect VPX object names."""
    with olefile.OleFileIO(path) as ole:
        data = ole.openstream("GameStg/GameData").read()
        records = list(re.finditer(rb"\x04\0\0\0CODE", data))
        require(len(records) == 1, "Missing or ambiguous embedded script")
        pos = records[0].end()
        size, = struct.unpack_from("<I", data, pos)
        require(0 < size <= 4194304 and pos + 4 + size <= len(data), "Invalid script size")
        embedded = data[pos+4:pos+4+size]
        objects = set()
        for storage in ole.listdir():
            if not re.fullmatch(r"GameItem\d+", storage[-1]):
                continue
            item = ole.openstream(storage).read()
            link = display_link(item)
            if link:
                require(displays is not None, "Display links require staging a table copy")
                displays["/".join(storage)] = link
            name = re.search(rb"NAME(.{4})", item, re.S)
            if name:
                n, = struct.unpack("<I", name[1])
                if n <= 512 and not n % 2:
                    objects.add(item[name.end():name.end()+n].decode("utf-16le").lower())
    for override in (path.with_suffix(".vbs"), path.parent / (path.parent.name + ".vbs")):
        if override.is_file():
            require(override.stat().st_size <= 4194304, "Oversized script override")
            return override.read_bytes(), objects, str(override)
    return embedded, objects, "embedded"


# Only transform executable spans. Handle deferred timer statements separately.
LITERAL = re.compile(r""""(?:[^"]|"")*"|'[^\n]*""")


def code_only(line, transform):
    out = []
    start = 0
    for m in LITERAL.finditer(line):
        out.extend([transform(line[start:m.start()]), m[0]])
        start = m.end()
    return "".join(out) + transform(line[start:])


def generated_feedback(match):
    # Only remove the patcher's feedback helpers. Never swallow a user's
    # additional procedures or custom playfield logic between them.
    body = match[0]
    procedures = re.findall(r"(?im)^\s*(?:Public |Private )?(?:Sub|Function)\s+(\w+)", body)
    require(procedures == ["PadStartSwitches", "PadShield", "PadShieldArrive", "PadSet", "PadMechs"],
            "Custom feedback needs review")
    require("Controller.GetMech(0)" in body and "PadSet 4," in body and
            len(re.findall(r"(?im)^\s*End Sub\s*$", body)) == 5, "Unrecognized sensor feedback")
    return ""


def convert(script, objects, profile, mapping=None):
    text = script.replace("\r\n", "\n")
    header = re.findall(r'^ExecuteGlobal GetTextFile\("(\w+\.vbs)"\)\s*$', text, re.I | re.M)
    require(len(header) == 1, "Ambiguous controller bootstrap")
    family = lookup({"padspike2.vbs": "spike2-vpx", "unspike.vbs": "unspike",
                     "controller.vbs": "vpmu"}, header[0].lower(), "loader")
    vpmu = family == "vpmu"
    games = re.findall(r'^Const cGameName\s*=\s*"([^"]+)"', text, re.I | re.M)
    require(games == [profile.rom if vpmu else profile.game], "Wrong or ambiguous game or edition")
    require(re.search(r"\bUseLamps\s*=\s*0\b", text, re.I), "Core must not own the lamp queue")
    require(not re.search(r"^\s*(?:Set\s+)?MotorCallback\s*=", text, re.I | re.M),
            "Custom poll hook needs review")
    if not vpmu:
        require(mapping and mapping["title"] == profile.game, "Matching source .vpxmap.json required")
    text = once(text, r'^On Error Resume Next\nExecuteGlobal GetTextFile\("\w+\.vbs"\)\n'
                r'If Err Then MsgBox [^\n]*\nOn Error GoTo 0$', "")
    text = re.sub(r'^(?:PadB2SName = "|Const B2ScGameName = "|Const Spike2UseVPMU = True)[^\n]*\n',
                  "", text, flags=re.I | re.M)
    if vpmu and re.search(r'(?im)^Set Controller\s*=\s*CreateObject\("VPMU\.Controller"\)', text):
        return direct_vpmu(text, objects, profile)
    require("pinmametimer" in objects and "kikitimer" not in objects, "Expected one PinMAMETimer")
    loader = (r'^LoadVPMALT "",\s*"spike2\.vbs",\s*[\d.]+$' if vpmu else
              r'^LoadVPM "\d+",\s*"' + re.escape(header[0]) + r'",\s*[\d.]+$')
    text = once(text, loader, 'Dim Controller\nSet Controller = CreateObject("Kiki.Controller")\n'
                f'LoadKiki "{profile.id}"')
    text = once(text, r'\bUseSolenoids\s*=\s*[12]\b', "UseSolenoids = 1")
    text = once(text, r'^[ \t]*vpmInit Me\n[ \t]*On Error Resume Next\n[ \t]*With Controller\n'
                r'(?:(?:[ \t]+(?:\.(?:GameName|SolMask|Run|HandleMechanics|HandleKeyboard|SplashInfoLine|'
                r'ShowDMDOnly|ShowFrame|ShowTitle|hidden)\b|If Err Then MsgBox|Err.Clear|On Error|'
                r"')[^\n]*)\n)+[ \t]*End With\n[ \t]*On Error GoTo 0$",
                "\tKikiInit Me\n\tKikiStartGame True\n\tIf Not Controller.Running Then Exit Sub")
    text = once(text, r'\bController\.Stop(?: : PadStopB2S)?', "KikiExit")
    text = re.sub(r'(?im)^\s*If B2SOnALT Then B2SController\.Stop$', "", text)
    if vpmu:
        # Kiki owns the simulated endpoint feedback. cvpmBallStack owns occupancy.
        require(profile.feedback, "Cannot establish ownership of generated motor feedback")
        text = once(text, r'^SolCallback\(GameOnSolenoid\) = "vpmNudge.SolGameOn"\n'
                    r'SolCallback\(\d+\) = "PadShield"[^\n]*\n[\s\S]*?'
                    r'^Sub PadMechs\n[\s\S]*?^End Sub\n', generated_feedback)
        text = once(text, r"^[ \t]*vpmNudge\.SolGameOn False$", "")
        text = once(text, r'^[ \t]*vpmTimer\.AddTimer \d+, "PadStartSwitches [^\n]*$', "")
        text = re.sub(r'(?im)^[ \t]*If KeyCode = LockBarKey Then Controller.Switch\(swLaunch\) = (True|False)$',
                      "", text)
    else:
        text = once(text, r"^(?:Dim PadTestFso, PadTestKeys\n)?Sub PadTestTimer_Timer\n[\s\S]*?^End Sub$",
                    "Sub PadTestTimer_Timer : Me.Enabled = False : End Sub")
    text = re.sub(r"(?im)^[ \t]*PadNudgeKey KeyCode.*$", "", text)
    text = once(text, r"If KeyDownHandler\(keycode\) Then Exit Sub",
                "If KeyCode = LeftTiltKey Then vpmNudge.DoNudge 90, 2\n"
                "\tIf KeyCode = RightTiltKey Then vpmNudge.DoNudge 270, 2\n"
                "\tIf KeyCode = CenterTiltKey Then vpmNudge.DoNudge 0, 2\n"
                "\tIf vpmKeyDown(KeyCode) Then Exit Sub")
    text = once(text, r"If KeyUpHandler\(keycode\) Then Exit Sub", "If vpmKeyUp(KeyCode) Then Exit Sub")
    return translate_io(text, objects, profile, family, mapping)


def poll_timer(text, objects):
    timers = objects & {"kikitimer", "pinmametimer"}
    for name in re.findall(r"(?im)^Sub (\w+)_Timer(?:\(\))?\s*:\s*PinMAMETimer_Timer\s*:\s*End Sub\s*$", text):
        require(name.lower() in objects and name.lower() not in ("pinmametimer", "kikitimer"),
                "Missing or recursive poll timer")
        require(re.search(rf"(?im)^\s*{name}\.Enabled\s*=\s*True\b", text), "Inactive poll timer")
        timers.add(name.lower())
    require(len(timers) == 1, "Expected exactly one poll timer")
    return timers.pop()


def game_permission(lower, callback):
    return f"""
    Dim permission
    permission = Controller.GetSwitchRule(swLLFlip, {lower})
    If permission = 0 Or permission = 1 Then
        If IsEmpty(CompatPermission) Or CompatPermission <> permission Then
            CompatPermission = permission
            {callback} (permission = 1)
        End If
    End If"""


def direct_vpmu(text, objects, profile):
    """Manual-ID VPMU tables keep their physics, callbacks, timers and lamp renderer."""
    timer = poll_timer(text, objects)
    require(re.search(r"(?im)^Const UseSolenoids\s*=\s*1\b", text), "Unsupported solenoid mode")
    require(not re.search(r"(?im)^\s*(?:LoadVPM\w*|Dim Controller|(?:Set )?LampCallback\s*=|\w*Compat\w*\s*=)", text),
            "Additional startup or callback needs review")
    text = once(text, r'^Set Controller\s*=\s*CreateObject\("VPMU\.Controller"\)'
                r'(?:[ \t]*:[ \t]*Controller\.GameName\s*=\s*cGameName)?[ \t]*$',
                'Dim Controller\nSet Controller = CreateObject("Kiki.Controller")\n'
                f'LoadKiki "{profile.id}"')
    init = re.compile(r"(?im)^[ \t]*vpmInit Me\n[ \t]*With Controller\n"
                      r"((?:[ \t]*(?:\.(?:GameName|SplashInfoLine|HandleKeyboard|ShowTitle|ShowDMDOnly|"
                      r"ShowFrame|SolMask|Run)\b|On Error |If Err Then MsgBox |Err.Clear|'|$)[^\n]*\n)+)"
                      r"[ \t]*End With[ \t]*$")
    startup = init.findall(text)
    require(len(startup) == 1 and len(re.findall(r"(?im)^\s*\.Run GetPlayerHWnd\s*$", startup[0])) == 1,
            "Unexpected controller initialization")
    flags = re.findall(r"(?im)^\s*If Err Then MsgBox Err.Description Else (\w+) = True\s*$", startup[0])
    require(len(flags) <= 1, "Ambiguous startup flag")
    flag = flags[0] + " = Controller.Running" if flags else ""
    text = init.sub('\tSet MotorCallback = GetRef("CompatTick")\n\tKikiInit Me\n\tKikiStartGame True\n'
                    f'\t{flag}\n\tIf Not Controller.Running Then Exit Sub\n\tCompatReset', text)
    text = once(text, r"^[ \t]*Controller\.Stop[ \t]*$", "\tKikiExit")
    text = once(text, r"^[ \t]*vpmKeyUp keycode[ \t]*$",
                f"\tvpmKeyUp keycode\n\tIf keycode = keyReset Then\n\t\t{flag}\n"
                "\t\tIf Controller.Running Then CompatReset\n\tEnd If")
    text = re.sub(r"(?im)If keycode = LockBarKey Or keycode = (\w+) Then Controller.Switch\(swLaunch\) = (True|False)",
                  r"If keycode = \1 Then KikiSw swLockbar, \2", text)

    # Replace the virtual GameOn output before resolving numeric coils. Its
    # VPMU number can be a real coin meter on Kiki.
    handlers = re.findall(r'(?im)^SolCallback\(GameOnSolenoid\)\s*=\s*"(\w+)"', text)
    require(len(handlers) <= 1, "Multiple GameOn handlers")
    game_on = ""
    if handlers:
        require(re.search(rf"(?im)^Sub {handlers[0]}\(", text), "Missing GameOn handler")
        text = once(text, r'^SolCallback\(GameOnSolenoid\)[ \t]*=[ \t]*"\w+"[ \t]*(?:\'.*)?$', "")
        lower = lookup({v: n for n, v in profile.names.items()}, "left flipper", "permission driver")
        game_on = game_permission(lower, handlers[0])
    drivers, switches, eos = {}, set(), {}
    # Recognize the table's end-angle tests, and give the normally closed
    # contacts a single writer (the Kiki loader), including at rest.
    for driver, number in profile.eos.items():
        pattern = (rf"^[ \t]*(\w+) = Abs\((\w+)\.CurrentAngle - \2\.EndAngle\) < 1[ \t]*$")
        candidates = [(v, obj) for v, obj in re.findall(pattern, text, re.I | re.M)
                      if re.search(rf"(?im): Controller\.Switch\({number}\) = {v}[ \t]*$", text)]
        require(len(candidates) == 1 and candidates[0][1].lower() in objects,
                f"Cannot identify EOS contact {number}")
        var, obj = candidates[0]
        text = once(text, rf"^([ \t]*If {var} <> (\w+) Then \2 = {var}) : Controller\.Switch\({number}\) = {var}[ \t]*$", r"\1")
        eos[driver] = obj
    registrations = [f"KikiAddFlipperEos {obj}, {profile.eos[n]}" for n, obj in eos.items()]
    text = once(text, r"^\tCompatReset$", "\t" + "\n\t".join(registrations + ["CompatReset"]))

    def contact(match):
        raw = (match["held"] or match["pulse"]).lower()
        if raw.isdecimal():
            switches.add(int(raw))
        else:
            require(raw in ("switchid", "switch"), f"Unknown dynamic contact {raw}")
        return f"CompatHold {raw}, " if match["held"] else f"CompatPulse {raw}"

    def span(code):
        for raw in re.findall(r"(?i)\bSolCallback\(([^)]+)\)", code):
            require(raw.isdecimal() and int(raw) in profile.names and int(raw) <= 68,
                    f"Unknown callback {raw}")
            require(int(raw) not in drivers, f"Duplicate callback {raw}")
            drivers[int(raw)] = int(raw)
        switches.update(map(int, re.findall(r"(?i)\b(?:DTHit|STHit|DTRaise)\s+(\d+)\b", code)))
        code = re.sub(r"(?i)\bController\.Switch\((?P<held>\w+)\)\s*=\s*"
                      r"|\bvpmTimer\.PulseSw\s+(?P<pulse>\w+)\b", contact, code)
        require(not re.search(r"(?i)\b(?:swLaunch|vpmTimer\.PulseSw|Controller\.Switch|GameOnSolenoid)\b", code),
                "Unhandled contact syntax")
        return code

    text = "\n".join(code_only(line, span) for line in text.split("\n"))
    require(set(eos) <= drivers.keys(), "Missing flipper callback")
    require(switches <= set(profile.switches.values()), f"Unknown switches {switches - set(profile.switches.values())}")
    text, motion, tick, reset = mechanism(text, profile)
    reserved = set(profile.eos.values()) | set(motion.get("contacts", []))
    require(not switches & reserved, "Duplicate switch ownership")
    require(not re.search(r"(?i)Controller\.ChangedGIStrings|Controller\.ChangedServos", text),
            "Multiple queue owners")
    text = once(text, r"^([ \t]*\w+[ \t]*=[ \t]*)Controller\.ChangedLamps[ \t]*$", r"\1CompatLighting()")
    lights = sorted(set(profile.lamps.values()))
    require(len(lights) == len(profile.lamps), "Ambiguous lamp or GI IDs")
    require(len(re.findall(r"(?i)\bController\.ChangedLamps\b", text)) == 0, "Multiple lamp readers")
    text += direct_helpers(sorted(set(profile.switches.values()) - reserved), lights, profile.gi,
                           game_on, tick, reset)
    return text, dict(family="vpmu", bootstrap="direct", profile=profile.id, timer=timer,
                      switches=sorted(switches), drivers=drivers, flippers=eos,
                      lights=lights, gi=sorted(profile.gi), mechanism=motion)


def mechanism(text, profile):
    # VPMU's rotary convention is degrees around one full turn. Only infer
    # geometry when the script and the machine inventory agree on the stops.
    reads = re.findall(r"(?im)^[ \t]*\w+\s*=\s*Controller\.GetMech\((\d+)\)[ \t]*$", text)
    if not reads and not re.search(r"(?i)\bController\.GetMech\b", text):
        return text, {}, "", ""
    require(reads == ["0"] and not profile.native_motion and
            len(re.findall(r"(?i)\bController\.GetMech\b", text)) == 1, "Ambiguous motor ownership")
    require(len(profile.motors) == 1, "Expected a single switch-targeted motor")
    motor, contacts = next(iter(profile.motors.items()))
    require(len(contacts) == 3, "Expected three position contacts")
    geometry = re.findall(r"(?im)\b(\w+)Places\s*=\s*Array\(\s*0,\s*120,\s*240,\s*360\s*\)", text)
    require(len(geometry) == 1, "Expected one three-stop rotary mechanism")
    window = re.findall(rf"(?im)^Const {geometry[0]}Window\s*=\s*(\d+(?:\.\d+)?)\b", text)
    require(len(window) == 1 and 0 < float(window[0]) < 60, "Unknown rotary sensor window")
    # Match the nominal period in VPMUnleashed/vpmu src/spike2/spike2_devices.cpp
    # toy_rules. A simulation parameter, not measured physical calibration.
    period = 3000
    report = dict(model="rotary", signed_drive=motor, contacts=contacts, period_ms=period,
                  window_degrees=float(window[0]), estimated=True, live_drive_verified=False)
    text = once(text, r"Controller\.GetMech\(0\)", "CompatAngle")
    text += f"""
Dim CompatAngle, CompatTime, CompatSensor(2)
Sub CompatMove
    Dim elapsed, direction, i, distance, closed, sensors, stamp
    stamp = GameTime
    elapsed = stamp - CompatTime
    CompatTime = stamp
    If elapsed < 0 Then elapsed = 0
    ' Bound a stalled frame so a position contact cannot be skipped.
    If elapsed > {period} * {geometry[0]}Window / 360 Then elapsed = {period} * {geometry[0]}Window / 360
    direction = Controller.Servo({motor})
    If Abs(direction) > 1 Then Err.Raise 5, "Kiki adapter", "Expected signed motor drive"
    CompatAngle = CompatAngle + direction * elapsed * 360.0 / {period}
    If CompatAngle >= 360 Then CompatAngle = CompatAngle - 360
    If CompatAngle < 0 Then CompatAngle = CompatAngle + 360
    sensors = Array({', '.join(map(str, contacts))})
    For i = 0 To 2
        distance = Abs(CompatAngle - i * 120)
        closed = (distance <= {geometry[0]}Window Or distance >= 360 - {geometry[0]}Window)
        If IsEmpty(CompatSensor(i)) Or CompatSensor(i) <> closed Then
            Controller.Switch(sensors(i)) = closed
            CompatSensor(i) = closed
        End If
    Next
End Sub
"""
    return text, report, "CompatMove", """If IsEmpty(CompatAngle) Then CompatAngle = 0
    CompatTime = GameTime
    Erase CompatSensor
    CompatMove"""


def direct_helpers(contacts, lights, gi, game_on, tick, reset):
    ids = ", ".join(map(str, lights))
    general = ", ".join(map(str, sorted(gi)))
    return f"""
Dim CompatHeld({max(contacts)}), CompatPermission, CompatPainted
Sub CompatValidate(ByVal n)
    Select Case n
        Case {', '.join(map(str, contacts))}
        Case Else
            Err.Raise 5, "Kiki adapter", "Invalid table switch " & n
    End Select
End Sub

Sub CompatHold(ByVal n, ByVal closed)
    CompatValidate n
    CompatHeld(n) = CBool(closed)
    Controller.Switch(n) = CompatHeld(n)
End Sub

Sub CompatPulse(ByVal n)
    CompatValidate n
    Controller.PulseSwitch n
End Sub

Sub CompatReset
    Dim i
    CompatPermission = Empty
    CompatPainted = False
    For i = 0 To KikiEosCount - 1
        KikiEosClosed(i) = Empty
    Next
    For i = 0 To UBound(CompatHeld)
        If Not IsEmpty(CompatHeld(i)) Then Controller.Switch(i) = CompatHeld(i)
    Next
    {reset}
End Sub

Sub CompatTick
    KikiTick
    {tick}{game_on}
End Sub

Function CompatLighting()
    Dim lamps, gi, rows(), count, i, n, ids
    lamps = Controller.ChangedLamps
    gi = Controller.ChangedGIStrings
    If Not CompatPainted Then
        ids = Array({ids})
        ReDim rows(UBound(ids), 1)
        For i = 0 To UBound(ids)
            n = ids(i)
            rows(i, 0) = n
            Select Case n
                Case {general or '-1'}
                    rows(i, 1) = Controller.GIString(n)
                Case Else
                    rows(i, 1) = Controller.Lamp(n)
            End Select
        Next
        CompatPainted = True
        CompatLighting = rows
    ElseIf Not IsArray(gi) Then
        CompatLighting = lamps
    ElseIf Not IsArray(lamps) Then
        CompatLighting = gi
    Else
        count = UBound(lamps) + 1
        ReDim rows(count + UBound(gi), 1)
        For i = 0 To count - 1
            rows(i, 0) = lamps(i, 0) : rows(i, 1) = lamps(i, 1)
        Next
        For i = 0 To UBound(gi)
            rows(count+i, 0) = gi(i, 0) : rows(count+i, 1) = gi(i, 1)
        Next
        CompatLighting = rows
    End If
End Function
"""


def translate_io(text, objects, profile, family, mapping):
    vpmu = family == "vpmu"
    switches, drivers, eos = {}, {}, {}
    aliases = {"sllflipper": 48, "slrflipper": 46, "sulflipper": 36, "surflipper": 34}

    def switch(raw):
        n = int(raw)
        if not n:
            return 0
        target = n if vpmu else lookup(profile.switches, n, "switch")
        require(target in profile.switches.values(), f"Unknown manual switch {target}")
        switches[n] = target
        return target

    def driver(raw):
        key = raw.lower()
        n = aliases[key] if key in aliases else int(key)
        if not n:
            return 0
        if vpmu:
            role = {48: "left flipper", 46: "right flipper"}.get(n)
            target = lookup({v: k for k, v in profile.names.items()}, role, "flipper") if role else n
        else:
            row = lookup(mapping["solenoids"], str(n), "solenoid")
            target = lookup(profile.drivers, tuple(row["coil"]), "driver")
        require(target in profile.names, f"Unknown manual driver {target}")
        drivers[n] = target
        return target

    def pulse(m):
        n = switch(m[1])
        return f"Controller.PulseSwitch {n}" if n else "CompatUnusedContact"

    def span(code):
        require(not re.search(r"(?i)Controller\.Switch\((?!\d+\))|\.Solenoid\s*=\s*(?!\s*\d+\b)\S"
                              r"|\.InitSw\s+(?![\d, ]+$)|\.InitSaucer\s+\w+,\s*(?!\s*\d+,)\S", code),
                "Dynamic hardware address needs review")
        code = re.sub(r"(?i)\bvpmTimer\.PulseSw[ \t]*(?:\([ \t]*)?(\d+)\b\)?", pulse, code)
        code = re.sub(r"(?i)Controller\.Switch\(0\)\s*=\s*[01]\b", "CompatUnusedContact", code)
        code = re.sub(r"(?i)Controller\.Switch\((\d+)\)",
                      lambda m: f"Controller.Switch({switch(m[1])})", code)
        code = re.sub(r"(?i)(\.InitSw\s+)([\d, ]+)",
                      lambda m: m[1] + ",".join(str(switch(x)) for x in m[2].split(",")), code)
        code = re.sub(r"(?i)(\.InitSaucer\s+\w+,\s*)(\d+)",
                      lambda m: m[1] + str(switch(m[2])), code)
        code = re.sub(r"(?i)(\.Solenoid\s*=\s*)(\d+)", lambda m: m[1] + str(driver(m[2])), code)
        return re.sub(r"(?i)\bSolCallback\((\w+)\)", lambda m: f"SolCallback({driver(m[1])})", code)

    lines = []
    for line in text.split("\n"):
        line = code_only(line, span)
        if re.match(r'(?i)^\s*vpmTimer\.AddTimer \d+, "vpmTimer\.PulseSw ', line):
            line = re.sub(r"(?i)vpmTimer\.PulseSw (\d+)", pulse, line, count=1)
        lines.append(line)
    text = "\n".join(lines)
    require(not re.search(r"(?im)^[^'\n]*\bvpmTimer\.PulseSw\b", text), "Dynamic pulse requires review")
    for n, handler in re.findall(r'(?im)^\s*SolCallback\((\d+)\)\s*=\s*"(\w+)"', text):
        n = int(n)
        if n not in profile.eos:
            continue
        sub = re.search(rf"(?ims)^Sub {handler}\b(.*?)^[ \t]*End Sub", text)
        require(sub, f"Missing {handler}")
        names = re.findall(r"(?i)\b(\w+)\.RotateToEnd\b", sub[1])
        require(len(names) == 1 and names[0].lower() in objects, f"Ambiguous flipper {handler}")
        eos[n] = names[0]
    require(set(eos) == set(profile.eos), "Missing flipper driver")
    registrations = [f"KikiAddFlipperEos {obj}, {profile.eos[n]}" for n, obj in eos.items()]
    text = once(text, "If Not Controller.Running Then Exit Sub",
                "If Not Controller.Running Then Exit Sub\n\t" + "\n\t".join(registrations))
    # cvpmBallStack.Reset replays the occupied contacts. Invalidate the loader's
    # angle cache after F3 so stationary flippers also report their end switches.
    text = once(text, r"If vpmKeyUp\(KeyCode\) Then Exit Sub",
                "If KeyCode = keyReset Then\n\t\tvpmKeyUp KeyCode\n"
                "\t\tDim idx\n\t\tFor idx = 0 To KikiEosCount - 1\n"
                "\t\t\tKikiEosClosed(idx) = Empty\n\t\tNext\n\t\tExit Sub\n\tEnd If\n"
                "\tIf vpmKeyUp(KeyCode) Then Exit Sub")
    text += "\nSub CompatUnusedContact : End Sub\n"
    # A game-enabled pseudo-coil would collide with a real output. Query
    # native flipper permission instead, retaining the last state if unknown.
    lower = next((i for i in eos if profile.names[i] == "left flipper"), None)
    require(lower, "Cannot locate the flipper permission rule")
    text = once(text, r"^([ \t]*)KikiInit Me$", r'\1Set MotorCallback = GetRef("CompatTick")\n\1KikiInit Me')
    text += f"""
Dim CompatPermission
Sub CompatTick
    KikiTick{game_permission(lower, "vpmNudge.SolGameOn")}
End Sub
"""
    text, lights = lighting(text, objects, profile, mapping, vpmu)
    if not vpmu:
        text = text.replace("vpmKeyUp KeyCode\n", "vpmKeyUp KeyCode\n\t\tCompatPainted = False\n")
    else:
        # The generated level cache can outlive the machine on F3. A new
        # snapshot also paints lamps already on when callback registration ends.
        text = once(text, r'^[ \t]*PadNext = 0$', "\tPadNext = 0\n\tCompatRefresh = True")
        text = once(text, r'^Sub PadUpdateLamps$', "Dim CompatRefresh\nSub PadUpdateLamps")
        text = once(text, r'^[ \t]*chg = Controller.ChangedLamps$', """    chg = Controller.ChangedLamps
    If CompatRefresh Then
        Dim snapshot
        snapshot = Controller.Lamps
        If IsArray(snapshot) Then
            For Each n In PadByLamp.Keys
                PadLevel(n) = snapshot(n)
            Next
            PadNext = 0
            CompatRefresh = False
        End If
    End If""")
        text = text.replace("vpmKeyUp KeyCode\n", "vpmKeyUp KeyCode\n\t\tCompatRefresh = True\n")
    require(not re.search(r"(?im)^\s*(?:LoadVPM|Controller\.Run|vpmInit|PadMechs)\b", text),
            "Legacy startup or feedback remains")
    require(len(set(drivers.values())) == len(drivers), "Duplicate driver mapping")
    return text, dict(family=family, profile=profile.id, switches=switches, drivers=drivers,
                      flippers=eos, lights=lights)


def lighting(text, objects, profile, mapping, vpmu):
    lights = {}
    if vpmu:
        # Keep the patcher's own level and RGB renderer. The loader calls it
        # via core's LampCallback with UseLamps disabled.
        text = once(text, r'^Sub LampTimer_Timer\(\)\n\s*PadMechs\nEnd Sub$',
                    "Sub LampTimer_Timer() : Me.Enabled = False : End Sub")
        for ids, name in re.findall(r"PadGroups\(\d+\) = Array\(Array\(([\d, ]+)\), Array\((\w+)\)", text):
            lights[name] = [int(x) for x in ids.split(",")]
        require(len(lights) == text.count(" = Array(Array("), "Unexpected lamp group")
    else:
        # The table's fading routine expects 0/1, not PWM. Keep the original
        # insert groups but apply all color channels from one queue read.
        rows = {**mapping["lamps"], **mapping["retrofit_lights"]["lights"]}
        calls = []
        for raw, name in re.findall(r"(?im)^\s*NFadeL (\d+), (\w+)", text):
            leds = lookup(rows, name, "insert")["leds"]
            require(int(raw) == 1000 + 100 * leds[0][0] + leds[0][1], f"Mismatched insert {name}")
            ids = [lookup(profile.lamps, tuple(pair), "LED") for pair in leds]
            lights[name] = ids
            if [profile.colors[i] for i in ids] == ["-R", "-G", "-B"]:
                calls.append(f"    CompatRGB {name}, " + ", ".join(f"levels({n})" for n in ids))
            else:
                level = f"levels({ids[0]})"
                for n in ids[1:]:
                    level = f"CompatPeak({level}, levels({n}))"
                calls.append(f"    {name}.State = {level} / 255")
        text = once(text, r'^Sub LampTimer_Timer\(\)\n[ \t]*Dim chgLamp, num, chg, ii\n'
                    r'[ \t]*chgLamp = Controller.ChangedLamps\n[ \t]*If Not IsEmpty\(chgLamp\) Then\n'
                    r'[ \t]*For ii = 0 To UBound\(chgLamp\)\n[ \t]*LampState\([^\n]*\n'
                    r'[ \t]*FadingLevel\([^\n]*\n[ \t]*Next\n[ \t]*End If\n[ \t]*UpdateLamps\n'
                    r'End Sub\n\nSub UpdateLamps\n'
                    r"(?:[ \t]*(?:'[^\n]*|NFadeL \d+, \w+[^\n]*)\n)+End Sub$",
                    lambda _: LAMP_TIMER.replace("@calls", "\n".join(calls)))
    require(lights and text.lower().count("controller.changedlamps") == 1, "Conflicting lamp readers")
    for name, ids in lights.items():
        require(name.lower() in objects, f"Missing VPX light {name}")
        require(all(i in profile.lamps.values() and i not in profile.gi for i in ids),
                f"Unsupported lamp or separate GI output {name}")
    return text, lights


LAMP_TIMER = """Dim CompatPainted
Function CompatPeak(ByVal a, ByVal b)
    If a > b Then CompatPeak = a Else CompatPeak = b
End Function

Sub LampTimer_Timer()
    If Not Controller.Running Then Exit Sub
    Dim changes, levels
    changes = Controller.ChangedLamps
    If Not IsArray(changes) And CompatPainted Then Exit Sub
    levels = Controller.Lamps
    If Not IsArray(levels) Then Exit Sub
@calls
    CompatPainted = True
End Sub

Sub CompatRGB(ByVal light, ByVal r, ByVal g, ByVal b)
    Dim peak
    peak = r
    If g > peak Then peak = g
    If b > peak Then peak = b
    If peak > 0 Then
        light.ColorFull = RGB(r * 255.0 / peak, g * 255.0 / peak, b * 255.0 / peak)
        light.Color = RGB(r * 18 / peak, g * 18 / peak, b * 18 / peak)
    End If
    light.State = peak / 255
End Sub"""


def stage(source, destination, profile, images, map_path=None, *, prepare_only=False):
    require(source.suffix.lower() == ".vpx", "Expected a VPX file")
    if prepare_only:
        require(images is None, "Choose preparation or an extracted game")
        images = "kiki/images"
    else:
        require(images is not None, "Missing images directory")
        images = images.resolve(strict=True)
        image = images / profile.id.replace("/", "-").lower()
        require((image / "games" / profile.game / "game").is_file(), "Missing extracted game")
    displays = {}
    data, objects, origin = read_table(source, displays)
    mapping = json.loads(map_path.read_bytes()) if map_path else None
    text, report = convert(data.decode("latin1"), objects, profile, mapping)
    require(not displays or report["family"] == "vpmu", "Mismatched display provider")
    require(profile.secondary or all(not link[2].endswith("=3") for link in displays.values()),
            "No secondary display in profile")
    report["displays"] = {k: dict(source=v[1], target=v[2]) for k, v in displays.items()}
    report["game_files_checked"] = not prepare_only
    output = text.replace("\n", "\r\n").encode("latin1")
    report.update(script_source=origin, script_sha256=hashlib.sha256(data).hexdigest(),
                  output_sha256=hashlib.sha256(output).hexdigest(), source=str(source.resolve()),
                  verified_gameplay=False)
    # VPX loads the same-stem VBS in preference to the embedded script.
    # Never replace a user's existing table, settings, helper, or state.
    destination.mkdir(parents=True, exist_ok=False)
    table = destination / source.name
    shutil.copyfile(source, table)
    if displays:
        with olefile.OleFileIO(table, write_mode=True) as ole:
            for storage, (changed, old, new) in displays.items():
                require(display_link(ole.openstream(storage).read()) == (changed, old, new),
                        "Display changed during staging")
                ole.write_stream(storage, changed)
    with table.open("rb") as stream:
        report["table_sha256"] = hashlib.file_digest(stream, "sha256").hexdigest()
    table.with_suffix(".vbs").write_bytes(output)
    table.with_suffix(".ini").write_text(
        f"[Plugin.Kiki]\nEnable = 1\nImagesPath = {images}\nStatesPath = kiki/states\n\n"
        "[Plugin.ScoreView]\nEnable = 1\n", encoding="utf-8")
    (destination / "mapping.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    return table


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path, help="New, isolated directory")
    parser.add_argument("--profile", required=True)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--images", type=Path, help="Parent of the extracted game directory")
    mode.add_argument("--prepare-only", action="store_true", help="Stage for review without game files")
    parser.add_argument("--map", type=Path, help="Matching source .vpxmap.json for SPIKE2-VPX or UnSpike")
    parser.add_argument("--repos", type=Path, default=Path(__file__).resolve().parents[2])
    args = parser.parse_args()
    try:
        print(stage(args.source, args.destination, Profile(args.repos, args.profile), args.images, args.map,
                    prepare_only=args.prepare_only))
    except (ValueError, OSError, KeyError, struct.error) as error:
        parser.error(str(error))
