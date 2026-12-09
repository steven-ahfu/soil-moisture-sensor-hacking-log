"""Read an AY-303Z with UnoNativeSwire or the UART-to-SWire bridge."""

import argparse
import binascii
import hashlib
import io
import tempfile
import time
from pathlib import Path

import serial


FLASH_SIZE = 0x80000
HEADER_SIZE = 32
BOOT_SLOTS = (0, 0x20000, 0x40000)


def read_flash(port, address, size):
    import TLSR825xComFlasher as swire
    stream = io.BytesIO()
    if not swire.FlashReadBlock(port, stream, address, size):
        raise RuntimeError(f"Flash read failed at or after 0x{address:x}")
    data = stream.getvalue()
    if len(data) != size:
        raise RuntimeError(f"Short flash read: {len(data)} of {size} bytes")
    return data


def native_read_flash(port, address, size):
    image = bytearray()
    while len(image) < size:
        offset = address + len(image)
        count = min(256, size - len(image))
        fields = offset.to_bytes(3, "big") + count.to_bytes(2, "big")
        for attempt in range(3):
            port.write(b"R" + fields)
            response = port.readline().strip()
            if response == b"ERR":
                continue
            if response != b"DATA":
                raise RuntimeError(f"Lost serial framing at 0x{offset:x}")
            packet = port.read(5 + count + 2)
            if len(packet) != 5 + count + 2:
                raise RuntimeError(f"Truncated serial packet at 0x{offset:x}")
            data = packet[5:-2]
            crc = binascii.crc_hqx(data, 0xffff)
            if packet[:5] == fields and packet[-2:] == crc.to_bytes(2, "big"):
                image.extend(data)
                break
        else:
            raise RuntimeError(f"Three unsuccessful reads at 0x{offset:x}")
        if len(image) % 65536 == 0:
            print(f"Read {len(image) // 1024} KiB of {size // 1024} KiB", flush=True)
    return bytes(image)


def find_header(port, read=None):
    read = read or read_flash
    for address in BOOT_SLOTS:
        header = read(port, address, HEADER_SIZE)
        if header[8:12] == b"KNLT" and len(set(header[:8])) > 1:
            return address, header
    raise RuntimeError("No recognizable Telink boot header at the expected slot addresses")


def backup(port, directory, address, header, read=None):
    read = read or read_flash
    directory.mkdir(parents=True, exist_ok=True)
    session = Path(tempfile.mkdtemp(prefix="sensor-A-", dir=directory))
    paths = []
    for index in (1, 2):
        print(f"Starting 512 KiB read {index} of 2", flush=True)
        data = read(port, 0, FLASH_SIZE)
        if data[address:address + HEADER_SIZE] != header:
            raise RuntimeError(f"Header changed in read {index}")
        path = session / f"factory-read-{index}.bin"
        with path.open("xb") as output:
            output.write(data)
        paths.append(path)
    first, second = (path.read_bytes() for path in paths)
    if len(first) != FLASH_SIZE or first != second:
        raise RuntimeError(f"Unverified reads in {session}: files differ or are incomplete")
    print(f"Verified two {FLASH_SIZE}-byte copies in {session}", flush=True)
    print(f"SHA-256 {hashlib.sha256(first).hexdigest()}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", default="COM4")
    parser.add_argument("--native", action="store_true", help="Use the UnoNativeSwire sketch on the Uno.")
    parser.add_argument("--backup-dir", type=Path, help="Save two verified reads here. Omit for a header check.")
    args = parser.parse_args()
    port = serial.Serial(baudrate=115200 if args.native else 500000,
                         timeout=2 if args.native else 0.1, write_timeout=2)
    port.dtr = False
    port.rts = False
    port.port = args.port
    with port:
        time.sleep(2)  # Some drivers pulse DTR on open and reset the Uno.
        port.reset_input_buffer()
        if args.native:
            port.write(b"I")
            if port.readline().strip() != b"UNO-SWIRE-1":
                raise RuntimeError("UnoNativeSwire sketch did not identify itself")
        else:
            import TLSR825xComFlasher as swire
            if not swire.set_sws_auto_speed(port):
                raise RuntimeError("No SWire reply from the sensor")
        try:
            if args.native:
                read = native_read_flash
                until = time.monotonic() + 75
                while time.monotonic() < until:
                    port.write(b"H")
                    if port.readline().strip() == b"HOLD":
                        break
                else:
                    raise RuntimeError("Sensor did not confirm its clock divider and CPU halt")
                print("Sensor confirmed its clock divider and CPU halt", flush=True)
            else:
                read = read_flash
                swire.rd_sws_wr_addr_usbcom(port, 0x0602, [0x05])
                if swire.sws_read_data(port, 0x0602) != [0x05]:
                    raise RuntimeError("Chip did not confirm a CPU halt")
            address, header = find_header(port, read)
            print(f"Read a Telink boot header at 0x{address:x}", flush=True)
            if args.backup_dir:
                backup(port, args.backup_dir, address, header, read)
        finally:
            if args.native:
                port.write(b"X")
                if port.readline().strip() != b"RELEASE":
                    print("Uno did not acknowledge the release command", flush=True)
            else:
                swire.sws_wr_addr_usbcom(port, 0x006F, [0x22])
            port.flush()


if __name__ == "__main__":
    main()
