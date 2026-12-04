#!/usr/bin/env python3
"""
Cryptographic key generator for MSCB Smart Pole Phase 1.

Generates a fresh 256-bit CSPRNG installation master key and 128-bit
installation salt formatted for `config/secrets.h` (never commit `secrets.h`).
"""

import secrets


def format_c_array(name: str, data: bytes) -> str:
    hex_bytes = [f"0x{b:02X}" for b in data]
    lines = []
    for i in range(0, len(hex_bytes), 8):
        lines.append("    " + ", ".join(hex_bytes[i : i + 8]))
    body = ",\n".join(lines)
    return f"static const uint8_t {name}[{len(data)}] = {{\n{body}\n}};"


def main() -> None:
    master_key = secrets.token_bytes(32)
    salt = secrets.token_bytes(16)
    print("// Generated using Python CSPRNG (`secrets.token_bytes`).")
    print("// Paste into config/secrets.h (which MUST remain gitignored).")
    print()
    print(format_c_array("MSCB_LORA_MASTER_KEY", master_key))
    print()
    print(format_c_array("MSCB_INSTALLATION_SALT", salt))


if __name__ == "__main__":
    main()
