"""Kontrollerar fotavtrycket för BL54L15 mot figur 11 i databladet, version 1.9."""
import os
import unittest

import pcbnew

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def expected_pads():
    """Nummer -> (x, y, bredd, höjd) i mm. Origo i modulens mitt, antennen mot +X, Y nedåt."""
    pads = {}
    for n in range(1, 17):
        pads[str(n)] = (4.80 - 0.75 * (n - 1), 4.497, 0.45, 0.60)
    for n in range(17, 28):
        pads[str(n)] = (-6.50, 3.75 - 0.75 * (n - 17), 0.60, 0.45)
    for n in range(28, 40):
        pads[str(n)] = (-6.45 + 0.75 * (n - 28), -4.497, 0.45, 0.60)
    return pads


class FootprintTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        library = os.path.join(PROJECT, "env-mon-coin.pretty")
        cls.footprint = pcbnew.FootprintLoad(library, "BL54L15") if os.path.isdir(library) else None

    def setUp(self):
        self.assertIsNotNone(self.footprint, "fotavtrycket BL54L15 saknas")

    def test_pads_match_datasheet(self):
        actual = {}
        for pad in self.footprint.Pads():
            self.assertNotIn(pad.GetNumber(), actual)
            box = pad.GetBoundingBox()
            actual[pad.GetNumber()] = tuple(pcbnew.ToMM(v) for v in (
                pad.GetPosition().x, pad.GetPosition().y, box.GetWidth(), box.GetHeight()))
        expected = expected_pads()
        self.assertEqual(sorted(actual), sorted(expected))
        for number, values in expected.items():
            for got, want in zip(actual[number], values):
                self.assertAlmostEqual(got, want, delta=0.005, msg=f"kontakt {number}")

    def test_corner_pads(self):
        for number, x, y in (("1", 4.80, 4.497), ("16", -6.45, 4.497), ("17", -6.50, 3.75),
                             ("27", -6.50, -3.75), ("28", -6.45, -4.497), ("39", 1.80, -4.497)):
            position = self.footprint.FindPadByNumber(number).GetPosition()
            self.assertAlmostEqual(pcbnew.ToMM(position.x), x, delta=0.005, msg=f"kontakt {number}")
            self.assertAlmostEqual(pcbnew.ToMM(position.y), y, delta=0.005, msg=f"kontakt {number}")

    def test_pads_have_copper_mask_and_paste(self):
        for pad in self.footprint.Pads():
            for layer in (pcbnew.F_Cu, pcbnew.F_Mask, pcbnew.F_Paste):
                self.assertTrue(pad.IsOnLayer(layer), f"kontakt {pad.GetNumber()}")

    def test_antenna_keepout(self):
        zones = list(self.footprint.Zones())
        self.assertEqual(len(zones), 1)
        zone = zones[0]
        box = zone.GetBoundingBox()
        edges = [pcbnew.ToMM(v) for v in (box.GetLeft(), box.GetRight(), box.GetTop(), box.GetBottom())]
        for got, want in zip(edges, (2.0, 7.0, -5.0, 3.5)):
            self.assertAlmostEqual(got, want, delta=0.01)
        self.assertTrue(zone.IsOnLayer(pcbnew.F_Cu) and zone.IsOnLayer(pcbnew.B_Cu))
        self.assertTrue(zone.GetDoNotAllowTracks())
        self.assertTrue(zone.GetDoNotAllowVias())
        self.assertTrue(zone.GetDoNotAllowZoneFills())
        self.assertFalse(zone.GetDoNotAllowPads())


if __name__ == "__main__":
    unittest.main()
