from hashlib import sha256
from hmac import digest
from struct import pack
import subprocess


def check_session(stream, i):
    result = b''
    for block in range(8):
        n = i * 8 + block
        raw = bytes((k + i + 32 * block) % 256 for k in range(32))
        reports = b''
        if i % 4:
            for j in range(1 + n % 4):
                mask = (n + j + i) % 5
                if mask in (0, 4):
                    continue
                a = float(n * 4 + j)
                reports += bytes([mask])
                if mask & 1:
                    reports += pack('<fff', a, -a, 1)
                if mask & 2:
                    reports += pack('<fff', -1, a + 2, -a - 3)
        result += digest(raw, sha256(reports).digest(), 'sha256') if reports else raw

    if stream.read(256) != result:
        raise SystemExit(f"Result mismatch in session {i}")
    if stream.read(4) != sha256(result).digest()[:4]:
        raise SystemExit(f"Header mismatch in session {i}")
    lines = [
        '--- KEY (OTP) ---', ' '.join(f'{v // 5:02d}' for v in result if v < 250),
        '--- KEY (normalized digits) ---', ''.join(str(v // 25) for v in result if v < 250),
        '--- KEY (binary) ---', ''.join(f'{v:08b}' for v in result),
        '--- KEY (raw hex) ---', *[result[k:k + 32].hex().upper() for k in range(0, 256, 32)],
    ]
    for number, line in enumerate(lines, 1):
        if stream.readline() != (line + '\n').encode():
            raise SystemExit(f"USB line {number} mismatch in session {i}")


with subprocess.Popen(['./fixtures'], stdout=subprocess.PIPE) as process:
    for session in range(4096):
        check_session(process.stdout, session)
    if process.stdout.read(1):
        raise SystemExit("Unexpected output after the final session")
    if process.wait() != 0:
        raise SystemExit(f"Fixture process exited with status {process.returncode}")

print('Verified 4096 deterministic sessions (1024 IMU off, 3072 mixed masks), 32768 hardware-stub fills, 1048576 result bytes, all headers, and all 16384 USB sections, against independent reference outputs.')
