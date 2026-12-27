"""Kontrollerar layoutens mått, orientering och kopparfria områden. DRC körs separat."""
import math
import os
import unittest

import pcbnew

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOARD = os.path.join(PROJECT, "env-mon-coin.kicad_pcb")
ORIGIN = (50.0, 50.0)  # kortets hörn vid antennkanten i KiCads koordinater
COPPER = {"F.Cu": pcbnew.F_Cu, "B.Cu": pcbnew.B_Cu}
POWER_NETS = ("VDD", "/VBAT", "/VBAT_CELL")


def xy(point):
    return pcbnew.ToMM(point.x) - ORIGIN[0], pcbnew.ToMM(point.y) - ORIGIN[1]


def rectangle(x1, y1, x2, y2):
    """Rektangel i kortets koordinater som KiCad-polygon."""
    poly = pcbnew.SHAPE_POLY_SET()
    poly.NewOutline()
    for x, y in ((x1, y1), (x2, y1), (x2, y2), (x1, y2)):
        poly.Append(pcbnew.FromMM(x + ORIGIN[0]), pcbnew.FromMM(y + ORIGIN[1]))
    return poly


class LayoutTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.board = pcbnew.LoadBoard(BOARD) if os.path.exists(BOARD) else None

    def setUp(self):
        self.assertIsNotNone(self.board, "layouten saknas")

    def pad(self, ref, number):
        footprint = self.board.FindFootprintByReference(ref)
        self.assertIsNotNone(footprint, ref)
        return footprint.FindPadByNumber(number)

    def assertPosition(self, point, x, y, message):
        got = xy(point)
        self.assertAlmostEqual(got[0], x, delta=0.01, msg=message)
        self.assertAlmostEqual(got[1], y, delta=0.01, msg=message)

    def assertNets(self, ref, expected):
        self.assertEqual({n: self.pad(ref, n).GetNetname() for n in expected}, expected)

    def copper_in(self, area, layer):
        """Nätnamn för ledare, vior och ifyllda zoner som når in i ytan. Lödytor räknas inte."""
        found = []
        for track in self.board.GetTracks():
            if track.IsOnLayer(layer):
                shape = pcbnew.SHAPE_POLY_SET()
                track.TransformShapeToPolygon(shape, layer, 0, pcbnew.FromMM(0.005), pcbnew.ERROR_INSIDE)
                shape.BooleanIntersection(area)
                if shape.Area() > 0:
                    found.append(track.GetNetname())
        for zone in self.board.Zones():
            if not zone.GetIsRuleArea() and zone.IsOnLayer(layer):
                shape = pcbnew.SHAPE_POLY_SET(zone.GetFilledPolysList(layer))
                shape.BooleanIntersection(area)
                if shape.Area() > 1e6:  # nm², avrundning längs kanten
                    found.append(zone.GetNetname())
        return found

    def test_outline(self):
        box = pcbnew.SHAPE_POLY_SET()
        self.assertTrue(self.board.GetBoardPolygonOutlines(box, False))
        box = box.BBox()
        self.assertPosition(box.GetOrigin(), 0, 0, "hörn")
        self.assertPosition(box.GetEnd(), 45, 64, "motsatt hörn")

    def test_sides(self):
        for footprint in self.board.GetFootprints():
            self.assertEqual(footprint.IsFlipped(), footprint.GetReference() == "BT1",
                             footprint.GetReference())

    def test_u1_orientation(self):
        self.assertPosition(self.pad("U1", "1").GetPosition(), 26.997, 2.20, "kontakt 1")
        self.assertPosition(self.pad("U1", "39").GetPosition(), 18.003, 5.20, "kontakt 39")

    def test_battery_polarity(self):
        self.assertNets("BT1", {"1": "/VBAT_CELL", "2": "GND"})
        marks = {item.GetText(): item for item in self.board.FindFootprintByReference("BT1").GraphicalItems()
                 if isinstance(item, pcbnew.PCB_TEXT) and item.GetLayer() == pcbnew.B_SilkS}
        for text, near, far in (("+", "1", "2"), ("-", "2", "1")):
            x = marks[text].GetPosition().x
            self.assertLess(abs(x - self.pad("BT1", near).GetPosition().x),
                            abs(x - self.pad("BT1", far).GetPosition().x), text)

    def test_battery_contact_clearance(self):
        center = self.board.FindFootprintByReference("BT1").GetPosition()
        self.assertPosition(center, 22.5, 47.5, "BT1")
        side = 1 if self.pad("BT1", "1").GetPosition().x > center.x else -1
        x1, x2 = sorted((22.5 + side * 9.05, 22.5 + side * 16.15))
        self.assertEqual(set(self.copper_in(rectangle(x1, 44.55, x2, 50.45), pcbnew.B_Cu)) - {"/VBAT_CELL"}, set())

    def test_battery_pad_clearance(self):
        """Pluspolen löds för hand och har ingen säkring, så jordkopparn hålls 0,5 mm bort."""
        area = pcbnew.SHAPE_POLY_SET()
        self.pad("BT1", "1").TransformShapeToPolygon(
            area, pcbnew.B_Cu, pcbnew.FromMM(0.49), pcbnew.FromMM(0.005), pcbnew.ERROR_INSIDE)
        self.assertEqual(set(self.copper_in(area, pcbnew.B_Cu)) - {"/VBAT_CELL"}, set())

    def test_antenna_keepout(self):
        for name, layer in COPPER.items():
            self.assertEqual(self.copper_in(rectangle(0, 0, 25.95, 4.95), layer), [], name)

    def test_ground_is_filled(self):
        for name, layer in COPPER.items():
            area = sum(zone.GetFilledPolysList(layer).Area() for zone in self.board.Zones()
                       if not zone.GetIsRuleArea() and zone.IsOnLayer(layer) and zone.GetNetname() == "GND")
            self.assertGreater(area / 1e12, 1000, name)  # mm²

    def test_battery_distance(self):
        cell_edge = xy(self.board.FindFootprintByReference("BT1").GetPosition())[1] - 12.25
        self.assertGreaterEqual(cell_edge - 5.0, 30.0)

    def test_u2_net_map(self):
        self.assertNets("U2", {"1": "GND", "2": "VDD", "3": "/SDA", "4": "/SCL",
                               "5": "GND", "6": "VDD", "7": "GND", "8": "VDD"})

    def test_j1_net_map(self):
        self.assertNets("J1", {"1": "VDD", "2": "/SWDIO", "3": "GND", "4": "/SWDCLK", "5": "GND",
                               "9": "GND", "10": "/nRESET"})

    def test_power_track_width(self):
        fine_pads = [pad.GetPosition() for ref in ("U1", "U2")
                     for pad in self.board.FindFootprintByReference(ref).Pads()
                     if pad.GetNetname() in POWER_NETS]
        checked = 0
        for track in self.board.GetTracks():
            if track.Type() == pcbnew.PCB_VIA_T or track.GetNetname() not in POWER_NETS:
                continue
            checked += 1
            if pcbnew.ToMM(track.GetWidth()) >= 0.5:
                continue
            for end in (track.GetStart(), track.GetEnd()):
                distance = min(math.hypot(end.x - p.x, end.y - p.y) for p in fine_pads)
                self.assertLessEqual(pcbnew.ToMM(int(distance)), 3.0, f"{track.GetNetname()} vid {xy(end)}")
        self.assertGreater(checked, 0)

    def test_mounting_holes(self):
        holes = sorted(xy(fp.GetPosition()) for fp in self.board.GetFootprints()
                       if fp.GetFPID().GetUniStringLibItemName() == "MountingHole_2.2mm_M2")
        self.assertEqual([(round(x, 2), round(y, 2)) for x, y in holes], [(4.0, 60.0), (41.0, 60.0)])


if __name__ == "__main__":
    unittest.main()
