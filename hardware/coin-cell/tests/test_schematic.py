"""Kontrollerar schemats nät och fotavtryck via en exporterad nätlista."""
import os
import re
import shutil
import subprocess
import tempfile
import unittest

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KICAD_CLI = shutil.which("kicad-cli") or "/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli"


class SchematicTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "board.net")
            subprocess.run(
                [KICAD_CLI, "sch", "export", "netlist", "--format", "kicadsexpr", "-o", path,
                 os.path.join(PROJECT, "env-mon-coin.kicad_sch")],
                check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            with open(path, encoding="utf-8") as f:
                netlist = f.read()
        components, nets = netlist.split("(nets", 1)
        cls.footprints = {}
        for block in components.split("(comp\n")[1:]:
            ref = re.search(r'\(ref "([^"]+)"\)', block).group(1)
            footprint = re.search(r'\(footprint "([^"]*)"\)', block)
            cls.footprints[ref] = footprint.group(1) if footprint else ""
        cls.nets = {}
        for block in re.split(r"\(net\s", nets)[1:]:
            name = re.search(r'\(name "([^"]*)"\)', block).group(1)
            for ref, pin in re.findall(r'\(ref "([^"]+)"\)\s*\(pin "([^"]+)"\)', block):
                cls.nets[ref, pin] = name

    def test_test_points(self):
        expected = {"TP1": "VDD", "TP2": "GND", "TP3": "/SDA", "TP4": "/SCL"}
        self.assertEqual({ref: self.nets.get((ref, "1")) for ref in expected}, expected)

    def test_module_footprint(self):
        self.assertEqual(self.footprints["U1"], "env-mon-coin:BL54L15")

    def test_battery_holder(self):
        self.assertEqual(self.footprints["BT1"], "env-mon-coin:MPD_BU2477SM-JJ-GTR")
        self.assertEqual(self.nets["BT1", "1"], "/VBAT_CELL")
        self.assertEqual(self.nets["BT1", "2"], "GND")

    def test_jumper_is_surface_mounted(self):
        self.assertEqual(self.footprints["JP1"],
                         "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical_SMD_Pin1Left")

    def test_every_component_has_a_footprint(self):
        self.assertGreaterEqual(len(self.footprints), 15)
        self.assertEqual([ref for ref, name in self.footprints.items() if not name], [])


if __name__ == "__main__":
    unittest.main()
