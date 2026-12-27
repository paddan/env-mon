#!/usr/bin/env python3
"""Generate the SolidCraft command script for the env-mon wall enclosure.

Layout (X up the wall, Y across, Z out from the wall):
  BME280 chamber (vented) | divider | battery bay | rib | XIAO bay (USB-C through +Y wall)

Every size and position is a SolidCraft parameter, so the design can be changed in the
Parameters table. Edge picks for fillets and chamfers are plain numbers computed from the
defaults; SolidCraft resolves them once and then follows the edges.

Usage:
  python3 enclosure/build.py                 # writes enclosure/enclosure.json
  python3 enclosure/build.py --check         # also writes enclosure/check.json (dummy parts)
"""

import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

# (name, expression, comment). Plain numbers are mm.
PARAMS = [
    # Parts
    ("bat_l", "50 mm", "battery length, measured"),
    ("bat_w", "35 mm", "battery width, measured"),
    ("bat_h", "6 mm", "battery thickness, measured"),
    ("xiao_w", "17.8 mm", "XIAO PCB along X"),
    ("xiao_l", "21 mm", "XIAO PCB along Y, USB-C end towards +Y"),
    ("xiao_t", "1 mm", "XIAO PCB thickness"),
    ("usb_ext", "1.2 mm", "how far USB-C sticks out past the PCB edge"),
    ("usb_h", "3.2 mm", "USB-C receptacle height above the PCB"),
    ("bme_bay", "16 mm", "inner length of the BME280 chamber"),
    # Shell
    ("wall", "2 mm", "side wall thickness, 1.6 or more"),
    ("floor_t", "3 mm", "back thickness, holds the keyholes, 2.5 or more"),
    ("lid_t", "1.6 mm", "lid plate thickness"),
    ("inner_h", "9 mm", "inside depth, bat_h + 2.5 or more"),
    ("r_out", "3 mm", "outer corner radius, less than 2*wall + 1"),
    ("edge_ch", "0.5 mm", "chamfer on the edges that lie on the print bed"),
    ("bat_gap", "1 mm", "space around the battery across Y"),
    ("bat_slack", "2 mm", "extra length for the battery's protection board and lead"),
    ("div_t", "1.6 mm", "divider between BME chamber and battery"),
    ("rib_t", "1.2 mm", "battery stop rib"),
    ("rib_h", "3 mm", "battery stop rib height"),
    ("xiao_up", "1.5 mm", "XIAO rails: room for wires on the underside pads"),
    ("rail_w", "1.5 mm", "XIAO rail width"),
    # Lid fit
    ("clr", "0.2 mm", "gap between lid lip and walls"),
    ("lip_h", "2 mm", "lid lip depth into the base"),
    ("lip_t", "1.2 mm", "lid lip thickness"),
    ("snap_r", "0.45 mm", "snap ridge radius on the lip"),
    ("groove_r", "0.5 mm", "snap groove radius in the walls"),
    ("snap_len", "15 mm", "length of each snap ridge"),
    # Openings
    ("usb_w", "11 mm", "USB-C opening width"),
    ("usb_oh", "5 mm", "USB-C opening height"),
    ("vent_w", "1.6 mm", "vent slot width"),
    ("vent_h", "5 mm", "side vent slot height"),
    ("vent_p", "3.2 mm", "vent pitch"),
    ("vent_n", "4", "side and lid vents per row, whole number 1-4"),
    ("end_n", "9", "end wall vents, whole number 2-9"),
    ("btn_d", "4 mm", "button hole, for a 6x6 mm switch with a 7-8 mm tall body"),
    ("sw", "6.4 mm", "button socket inside size"),
    ("sock_h", "3 mm", "button socket depth"),
    ("key_d", "8.5 mm", "keyhole entry, screw head 8 mm or less"),
    ("key_slot", "4.2 mm", "keyhole slot, screw shank 4 mm or less"),
    ("key_len", "10 mm", "keyhole slot length"),
    ("key_lip", "1.2 mm", "material under the screw head"),
    ("key_sp", "24 mm", "distance between the two keyholes"),
    # Derived
    ("inner_w", "bat_w + 2*bat_gap", "derived"),
    ("bat_bay", "bat_l + bat_slack", "derived"),
    ("xiao_bay", "xiao_w + 4 mm", "derived"),
    ("inner_l", "bme_bay + div_t + bat_bay + rib_t + xiao_bay", "derived"),
    ("L", "inner_l + 2*wall", "derived: outer length"),
    ("W", "inner_w + 2*wall", "derived: outer width"),
    ("Hb", "floor_t + inner_h", "derived: base height"),
    ("x_div", "wall + bme_bay", "derived"),
    ("x_rib", "x_div + div_t + bat_bay", "derived"),
    ("x_pcb", "x_rib + rib_t + 2 mm", "derived: XIAO PCB start"),
    ("y_pcb", "W - wall - usb_ext - xiao_l", "derived: XIAO PCB start"),
    ("pcb_top", "floor_t + xiao_up + xiao_t", "derived"),
    ("snap_z", "Hb - 1 mm", "derived: snap ridge height"),
    ("key_x", "x_div + div_t + 0.6*bat_bay", "derived"),
    ("btn_x", "wall + bme_bay/2", "derived"),
    ("btn_y", "W - wall - 8 mm", "derived"),
]


def defaults():
    """Evaluate the parameters in Python, for edge picks and expected values."""
    env = {}
    for name, expr, _ in PARAMS:
        env[name] = eval(expr.replace(" mm", ""), {}, env)  # noqa: S307 - our own table
    return env


def cmd(command, **params):
    return {"command": command, "params": params}


def box(name, corner, size, op, targets=None, body_name=None):
    p = {"name": name, "corner": corner, "length": size[0], "width": size[1], "height": size[2],
         "operation": op}
    if targets:
        p["targets"] = targets
    if body_name:
        p["body_name"] = body_name
    return {"command": "solid.box", "params": p}


def cyl(name, base, r, h, axis, op, targets):
    return cmd("solid.cylinder", name=name, base=base, radius=r, height=h, axis=axis,
               operation=op, targets=targets)


def script():
    v = defaults()
    L, W, Hb, lid_t = v["L"], v["W"], v["Hb"], v["lid_t"]
    c = []
    for name, expr, comment in PARAMS:
        unit = "" if name in ("vent_n", "end_n") else None
        p = {"name": name, "expression": expr, "comment": comment}
        if unit is not None:
            p["unit"] = unit
        c.append(cmd("parameters.add", **p))

    # Outer blocks and their 3D edge treatment
    c.append(box("Base block", [0, 0, 0], ["L", "W", "Hb"], "new", body_name="Base"))
    c.append(box("Lid plate", [0, 0, "Hb"], ["L", "W", "lid_t"], "new", body_name="Lid"))
    corners = [[x, y, z] for z in (Hb / 2, Hb + lid_t / 2) for x in (0, L) for y in (0, W)]
    c.append(cmd("solid.fillet", name="Corners", edges=corners, radius="r_out"))
    c.append(cmd("solid.chamfer", name="Base bed edge", edges=[[L / 2, 0, 0]],
                 distance="edge_ch", body="Base"))
    c.append(cmd("solid.chamfer", name="Lid bed edge", edges=[[L / 2, 0, Hb + lid_t]],
                 distance="edge_ch", body="Lid"))

    # Base: cavity, then everything joined inside it, then the cuts
    c.append(box("Cavity", ["wall", "wall", "floor_t"], ["inner_l", "inner_w", "Hb"], "cut", ["Base"]))
    c.append(box("Divider", ["x_div", "wall", "floor_t"], ["div_t", "inner_w", "inner_h - lip_h"],
                 "join", ["Base"]))
    c.append(box("Battery stop", ["x_rib", "wall", "floor_t"], ["rib_t", "inner_w", "rib_h"],
                 "join", ["Base"]))
    c.append(box("XIAO rail", ["x_pcb", "y_pcb", "floor_t"], ["rail_w", "xiao_l", "xiao_up"],
                 "join", ["Base"]))
    c.append(cmd("solid.pattern.rectangular", name="XIAO rails", features=["XIAO rail"],
                 dir1=[1, 0, 0], count1=2, spacing1="xiao_w - rail_w"))
    c.append(box("Wire notch", ["x_div - 0.5 mm", "wall + 2 mm", "Hb - lip_h - 3 mm"],
                 ["div_t + 1 mm", "6 mm", "3.5 mm"], "cut", ["Base"]))
    c.append(box("USB-C opening", ["x_pcb + xiao_w/2 - usb_w/2", "W - wall - 1 mm",
                                   "pcb_top + usb_h/2 - usb_oh/2"],
                 ["usb_w", "wall + 2 mm", "usb_oh"], "cut", ["Base"]))
    c.append(box("Side vent", ["wall + 2 mm", "-1 mm", "floor_t + 2 mm"],
                 ["vent_w", "W + 2 mm", "vent_h"], "cut", ["Base"]))
    c.append(cmd("solid.pattern.rectangular", name="Side vents", features=["Side vent"],
                 dir1=[1, 0, 0], count1="vent_n", spacing1="vent_p"))
    c.append(box("End vent", ["-1 mm", "wall + 3 mm", "floor_t + 2 mm"],
                 ["wall + 2 mm", "vent_w", "vent_h"], "cut", ["Base"]))
    c.append(cmd("solid.pattern.rectangular", name="End vents", features=["End vent"],
                 dir1=[0, 1, 0], count1="end_n", spacing1="(inner_w - 6 mm - vent_w)/(end_n - 1)"))
    c.append(cyl("Keyhole entry", ["key_x", "W/2 - key_sp/2", "-1 mm"], "key_d/2", "floor_t + 2 mm",
                 "Z", "cut", ["Base"]))
    c.append(box("Keyhole slot", ["key_x", "W/2 - key_sp/2 - key_slot/2", "-1 mm"],
                 ["key_len", "key_slot", "floor_t + 2 mm"], "cut", ["Base"]))
    c.append(box("Keyhole head", ["key_x", "W/2 - key_sp/2 - key_d/2", "key_lip"],
                 ["key_len", "key_d", "floor_t"], "cut", ["Base"]))
    c.append(cmd("solid.pattern.rectangular", name="Keyholes",
                 features=["Keyhole entry", "Keyhole slot", "Keyhole head"],
                 dir1=[0, 1, 0], count1=2, spacing1="key_sp"))
    c.append(cyl("Snap groove", ["wall", "wall", "snap_z"], "groove_r", "inner_l", "X", "cut", ["Base"]))
    c.append(cmd("solid.pattern.rectangular", name="Snap grooves", features=["Snap groove"],
                 dir1=[0, 1, 0], count1=2, spacing1="inner_w"))

    # Lid: lip ring with its snap ridges, then joins, then cuts
    c.append(box("Lip", ["wall + clr", "wall + clr", "Hb - lip_h"],
                 ["inner_l - 2*clr", "inner_w - 2*clr", "lip_h"], "join", ["Lid"]))
    c.append(box("Lip hollow", ["wall + clr + lip_t", "wall + clr + lip_t", "Hb - lip_h - 1 mm"],
                 ["inner_l - 2*clr - 2*lip_t", "inner_w - 2*clr - 2*lip_t", "lip_h + 1 mm"],
                 "cut", ["Lid"]))
    c.append(cyl("Snap ridge", ["wall + 10 mm", "wall + clr", "snap_z"], "snap_r", "snap_len",
                 "X", "join", ["Lid"]))
    c.append(cmd("solid.pattern.rectangular", name="Snap ridges", features=["Snap ridge"],
                 dir1=[1, 0, 0], count1=2, spacing1="inner_l - 20 mm - snap_len",
                 dir2=[0, 1, 0], count2=2, spacing2="inner_w - 2*clr"))
    c.append(box("Lid divider", ["x_div", "wall + clr + lip_t", "Hb - lip_h + 0.2 mm"],
                 ["div_t", "inner_w - 2*clr - 2*lip_t", "lip_h - 0.2 mm"], "join", ["Lid"]))
    c.append(box("Button socket", ["btn_x - sw/2 - 1 mm", "btn_y - sw/2 - 1 mm", "Hb - sock_h"],
                 ["sw + 2 mm", "sw + 2 mm", "sock_h"], "join", ["Lid"]))
    c.append(box("USB hold-down", ["x_pcb + xiao_w/2 - 3 mm", "W - wall - usb_ext - 7 mm",
                                   "pcb_top + usb_h + 0.1 mm"],
                 ["6 mm", "7 mm - clr", "Hb - pcb_top - usb_h - 0.1 mm"], "join", ["Lid"]))
    c.append(box("Socket hole", ["btn_x - sw/2", "btn_y - sw/2", "Hb - sock_h - 1 mm"],
                 ["sw", "sw", "sock_h + 1 mm"], "cut", ["Lid"]))
    c.append(cyl("Button hole", ["btn_x", "btn_y", "Hb - 1 mm"], "btn_d/2", "lid_t + 2 mm",
                 "Z", "cut", ["Lid"]))
    c.append(box("Lid vent", ["wall + 3 mm", "wall + 3 mm", "Hb - 1 mm"],
                 ["vent_w", "14 mm", "lid_t + 2 mm"], "cut", ["Lid"]))
    c.append(cmd("solid.pattern.rectangular", name="Lid vents", features=["Lid vent"],
                 dir1=[1, 0, 0], count1="vent_n", spacing1="vent_p"))

    # Folders, so the timeline reads as the parts of the box
    for folder, feats in [
        ("Shell", ["Base block", "Lid plate", "Corners", "Base bed edge", "Lid bed edge", "Cavity"]),
        ("Base interior", ["Divider", "Battery stop", "XIAO rail", "XIAO rails", "Wire notch"]),
        ("Openings", ["USB-C opening", "Side vent", "Side vents", "End vent", "End vents"]),
        ("Wall mount", ["Keyhole entry", "Keyhole slot", "Keyhole head", "Keyholes"]),
        ("Lip and snap fit", ["Snap groove", "Snap grooves", "Lip", "Lip hollow", "Snap ridge",
                              "Snap ridges"]),
        ("Lid", ["Lid divider", "Button socket", "USB hold-down",
                 "Socket hole", "Button hole", "Lid vent", "Lid vents"]),
    ]:
        c.append(cmd("timeline.group", name=folder, features=feats))

    # Print setup and looks
    c.append(cmd("body.print_face", body="Base", point=[v["wall"] + 5, W / 2, 0]))
    c.append(cmd("body.print_face", body="Lid", point=[L / 2, W / 2, Hb + lid_t]))
    c.append(cmd("appearance.assign", bodies=["Base"], color="#3a3f47"))
    c.append(cmd("appearance.assign", bodies=["Lid"], color="#e6e6e6"))
    return {"commands": c}


def check_script(build):
    """The build plus dummy parts, to check fit with inspect.interference."""
    v = defaults()
    xc = v["x_pcb"] + v["xiao_w"] / 2
    parts = [
        box("Dummy battery", ["x_div + div_t + 1 mm", "wall + bat_gap", "floor_t"],
            ["bat_l", "bat_w", "bat_h"], "new", body_name="Battery"),
        box("Dummy PCB", ["x_pcb", "y_pcb", "floor_t + xiao_up"], ["xiao_w", "xiao_l", "xiao_t"],
            "new", body_name="XIAO"),
        box("Dummy USB", [xc - 4.5, "W - wall - 7.5 mm", "pcb_top"], ["9 mm", "7.5 mm", "usb_h"],
            "new", body_name="USB"),
        box("Dummy shield", ["x_pcb + 1 mm", "y_pcb + 1 mm", "pcb_top"], ["xiao_w - 2 mm", "12 mm", "2.4 mm"],
            "new", body_name="Shield"),
        box("Dummy BME", ["wall + 1.5 mm", "wall + 1 mm", "floor_t"], ["11.8 mm", "14.5 mm", "2.6 mm"],
            "new", body_name="BME280"),
        box("Dummy switch", ["btn_x - 3 mm", "btn_y - 3 mm", "Hb - 3.5 mm"], ["6 mm", "6 mm", "3.5 mm"],
            "new", body_name="Switch"),
        cmd("solid.cylinder", name="Dummy actuator", base=["btn_x", "btn_y", "Hb - 0.1 mm"],
            diameter="3.5 mm", height="lid_t + 1 mm", operation="new", body_name="Actuator"),
    ]
    return {"commands": build["commands"] + parts + [
        cmd("inspect.interference", exclude_pairs=[["Base", "Lid", "snap ridges in grooves"],
                                                   ["Switch", "Actuator", "same part"]]),
    ]}


if __name__ == "__main__":
    build = script()
    (HERE / "enclosure.json").write_text(json.dumps(build, indent=1) + "\n")
    if "--check" in sys.argv:
        (HERE / "check.json").write_text(json.dumps(check_script(build), indent=1) + "\n")
    v = defaults()
    print(f"outer {v['L']:.1f} x {v['W']:.1f} x {v['Hb'] + v['lid_t']:.1f} mm")
