# /// script
# requires-python = ">=3.10"
# dependencies = ["pyserial>=3.5,<4", "qrcode>=8,<9", "reportlab>=4,<5"]
# ///
"""Print a local A4 cut-out label for a USB-connected EnvMon. Never log the payload."""
import argparse
import io
import os
from pathlib import Path
import re
import tempfile
import time

import qrcode
import serial
from reportlab.lib.pagesizes import A4
from reportlab.lib.units import mm
from reportlab.pdfgen.canvas import Canvas


def read_label(port):
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        try:
            with serial.Serial(port=None, baudrate=115200, timeout=0.4, write_timeout=1) as usb:
                usb.dtr, usb.rts = True, False
                usb.port = port
                usb.open()
                while time.monotonic() < deadline:
                    usb.write(b"ENVMON-LABEL\n")
                    until = time.monotonic() + 1
                    while time.monotonic() < until:
                        match = re.fullmatch(rb"ENVMON-LABEL ([0-9A-F]{12}) (MT:[A-Z0-9.\-]+) (\d{11})", usb.readline().strip())
                        if match:
                            return tuple(value.decode("ascii") for value in match.groups())
        except serial.SerialException:
            # The USB device can briefly disappear while the board reboots.
            time.sleep(0.25)
    raise SystemExit("No label received. Check the port, firmware and BME280 or close the serial monitor.")


def render(serial_id, payload, manual):
    qr = qrcode.QRCode(error_correction=qrcode.constants.ERROR_CORRECT_M, border=4)
    qr.add_data(payload, optimize=0)
    matrix = qr.get_matrix()
    buf = io.BytesIO()
    pdf = Canvas(buf, pagesize=A4, invariant=True)
    pdf.setTitle("EnvMon " + serial_id)
    pdf.translate(18 * mm, A4[1] - 40 * mm)
    pdf.scale(mm, mm)
    pdf.setLineWidth(0.12)
    for x, dx in ((0, -1), (36, 1)):
        for y, dy in ((0, -1), (20, 1)):
            pdf.line(x + dx * 0.6, y, x + dx * 3, y)
            pdf.line(x, y + dy * 0.6, x, y + dy * 3)
    pitch = 19 / len(matrix)
    path = pdf.beginPath()
    for y, row in enumerate(matrix):
        for x, black in enumerate(row):
            if black:
                path.rect(0.5 + x * pitch, 19.5 - (y + 1) * pitch, pitch, pitch)
    pdf.drawPath(path, stroke=0, fill=1)
    pdf.setFont("Helvetica-Bold", 3.8)
    pdf.drawString(19.4, 14.2, "EnvMon")
    pdf.setFont("Helvetica", 2.0)
    pdf.drawString(19.5, 10.9, "Matter / Thread")
    pdf.setFont("Courier-Bold", 1.94)
    pdf.drawString(19.5, 6.7, f"{manual[:4]}-{manual[4:7]}-{manual[7:]}")
    pdf.setFont("Courier", 1.88)
    pdf.drawString(19.5, 3.4, serial_id)
    pdf.setFont("Helvetica", 3)
    pdf.drawString(0, -9, "EnvMon    /    36 × 20 mm    /    Skriv ut i 100 % och klipp längs skärmärkena.")
    pdf.save()
    return buf.getvalue()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="USB serial port, e.g. /dev/cu.usbmodem103401")
    args = parser.parse_args()
    serial_id, payload, manual = read_label(args.port)
    data = render(serial_id, payload, manual)
    folder = Path(__file__).resolve().parents[1] / "labels"
    folder.mkdir(mode=0o700, exist_ok=True)
    target = folder / f"EnvMon-{serial_id}.pdf"
    if target.is_file() and target.read_bytes() == data:
        print(f"Label unchanged: {target}")
        return
    with tempfile.NamedTemporaryFile(dir=folder, delete=False) as tmp:
        tmp.write(data)
    os.replace(tmp.name, target)
    print(target)


if __name__ == "__main__":
    main()
