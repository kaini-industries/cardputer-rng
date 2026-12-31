"""Check fresh, disposable Cardputer exports locally. Prints only aggregate counts."""
import argparse
import hashlib
import re
import sys
import time

START = b'--- KEY (OTP) ---'

def parse(lines):
    """Return the bytes only if all four representations agree."""
    if len(lines) != 14 or lines[1] != b'--- KEY (normalized digits) ---':
        return None
    if lines[3] != b'--- KEY (binary) ---' or lines[5] != b'--- KEY (raw hex) ---':
        return None
    if not all(re.fullmatch(b'[0-9A-F]{64}', line) for line in lines[6:]):
        return None
    data = bytes.fromhex(b''.join(lines[6:]).decode('ascii'))
    if lines[4] != ''.join(f'{v:08b}' for v in data).encode():
        return None
    accepted = [v for v in data if v < 250]
    if lines[0] != ' '.join(f'{v//5:02d}' for v in accepted).encode():
        return None
    if lines[2] != ''.join(str(v//25) for v in accepted).encode():
        return None
    return data

def observe(port, count, seconds):
    deadline = time.monotonic() + seconds
    seen = set()
    ones = good = damaged = 0
    lines = None
    pending = b''
    while good < count and time.monotonic() < deadline:
        pending += port.read(256)
        while b'\n' in pending:
            line, pending = pending.split(b'\n', 1)
            line = line.removesuffix(b'\r')
            if line == START:
                if lines is not None:
                    damaged += 1
                lines = []
            elif lines is not None:
                lines.append(line)
                if len(lines) == 14:
                    data = parse(lines)
                    lines = None
                    if data is None:
                        damaged += 1
                        print('Incomplete or inconsistent export. Confirm again with U then Y.',flush=True)
                        continue
                    seen.add(hashlib.sha256(data).digest())
                    ones += sum(v.bit_count() for v in data)
                    good += 1
                    print(f'{good}/{count} exports matched across all four formats.',flush=True)
                    if good == count:
                        break
                    print('Press Enter for a new disposable result, then U and Y separately.',flush=True)
        if len(pending) > 4096:
            damaged += 1
            pending = b''
            lines = None
    damaged += int(lines is not None)
    print(f'Complete exports {good}, distinct results {len(seen)}, interrupted or invalid {damaged}.')
    if good:
        print(f'One bits {ones} of {good * 2048} ({ones * 100 / (good * 2048):.2f}%).')
    if len(seen) < good:
        print('Repeated output. Exporting the same result twice also causes this.')
    print('This checks app output only. Bit counts cannot establish physical entropy.')
    return 0 if good == count and good == len(seen) and not damaged else 1

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True, help='Local serial device for the Cardputer')
    parser.add_argument('--count', type=int, default=4)
    parser.add_argument('--seconds', type=int, default=180)
    args = parser.parse_args()
    if not 1 <= args.count <= 100 or not 1 <= args.seconds <= 3600:
        parser.error('Use 1–100 results and 1–3600 seconds.')
    try:
        import serial
    except ImportError:
        sys.exit('Use Python with pyserial installed, such as the PlatformIO Python environment.')
    try:
        with serial.Serial(args.port, 115200, timeout=0.2) as port:
            port.reset_input_buffer()
            print('Generate a new disposable key. Press and release U, then Y. Never use these test values.',flush=True)
            return observe(port, args.count, args.seconds)
    except (serial.SerialException, OSError):
        sys.exit('Serial port unavailable or disconnected. Close other monitors and check the Cardputer port.')

if __name__ == '__main__':
    sys.exit(main())
