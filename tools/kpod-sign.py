#!/usr/bin/env python3
"""Sign .kpod files so EmbrinOS will install them (POD-05).

  kpod-sign.py keygen          make your key once; writes the public half into the kernel
  kpod-sign.py sign FILE...    add (or replace) the signature of each file

The private key is kept outside the project, in ~/.embrinos/signing-key.pem, or where
EMBRINOS_SIGNING_KEY says. Keep a copy of it: without it you cannot sign for boards that already
carry its public key. Needs the Python package "cryptography".
"""
import os
import pathlib
import struct
import sys

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature

ROOT = pathlib.Path(__file__).resolve().parents[1]
PUBLIC = ROOT / "kernel" / "services" / "sign" / "pubkey.c"
MAGIC = struct.pack("<I", 0x31474953)  # "SIG1", as in kernel/services/sign/sign.h
TRAILER = len(MAGIC) + 64


def key_path() -> pathlib.Path:
    return pathlib.Path(os.environ.get("EMBRINOS_SIGNING_KEY")
                        or pathlib.Path.home() / ".embrinos" / "signing-key.pem")


def public_c(key: ec.EllipticCurvePrivateKey) -> str:
    n = key.public_key().public_numbers()
    raw = n.x.to_bytes(32, "big") + n.y.to_bytes(32, "big")
    rows = "".join("    " + " ".join(f"0x{b:02x}," for b in raw[i:i + 12]) + "\n"
                   for i in range(0, 64, 12))
    return ("/* Written by tools/kpod-sign.py keygen: the public half of the Pod signing key. */\n"
            '#include "sign.h"\n\n'
            f"const uint8_t kpod_public_key[64] = {{\n{rows}}};\n")


def strip(data: bytes) -> bytes:
    """The file without a signature it may already have."""
    if len(data) > TRAILER and data[-TRAILER:-64] == MAGIC:
        return data[:-TRAILER]
    return data


def signed(data: bytes, key: ec.EllipticCurvePrivateKey) -> bytes:
    body = strip(data)
    r, s = decode_dss_signature(key.sign(body, ec.ECDSA(hashes.SHA256())))
    return body + MAGIC + r.to_bytes(32, "big") + s.to_bytes(32, "big")


def load() -> ec.EllipticCurvePrivateKey:
    return serialization.load_pem_private_key(key_path().read_bytes(), password=None)


def keygen() -> int:
    path = key_path()
    if path.exists():
        print(f"Using the key already in {path}")
        key = load()
    else:
        key = ec.generate_private_key(ec.SECP256R1())
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(path, "xb") as f:
            f.write(key.private_bytes(serialization.Encoding.PEM,
                                      serialization.PrivateFormat.PKCS8,
                                      serialization.NoEncryption()))
        os.chmod(path, 0o600)
        print(f"New private key: {path}")
    PUBLIC.write_text(public_c(key), newline="\n")
    print(f"Public key: {PUBLIC}")
    return 0


def main() -> int:
    if sys.argv[1:] == ["keygen"]:
        return keygen()
    if len(sys.argv) < 3 or sys.argv[1] != "sign":
        print(__doc__, file=sys.stderr)
        return 2
    if not key_path().exists():
        # Building Pods still works without a key; the board's Menu will refuse the files.
        print(f"kpod-sign: no key at {key_path()}; NOT signed")
        return 0
    key = load()
    if public_c(key) != PUBLIC.read_text():
        print("kpod-sign: this key does not match the public key in the kernel", file=sys.stderr)
        return 1
    for name in sys.argv[2:]:
        path = pathlib.Path(name)
        path.write_bytes(signed(path.read_bytes(), key))
        print(f"signed {path.name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
