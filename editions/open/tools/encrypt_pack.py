#!/usr/bin/env python3
"""Open-source ITOPEN01 AES-128-CBC resource pack encryption tool."""
import argparse
import secrets
import zipfile
from pathlib import Path

from cryptography.hazmat.primitives import padding
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

MAGIC = b"ITOPEN01"
IV_SIZE = 16
HEADER_SIZE = len(MAGIC) + IV_SIZE
DEFAULT_KEY_HEX = "91c4e8a20b7f3d5618e2a94c70b5f13d"
PLAIN_MANIFESTS = {"manifest.json", "pack_manifest.json"}


def parse_key(hex_key: str) -> bytes:
    raw = bytes.fromhex(hex_key)
    if len(raw) != 16:
        raise ValueError("Key must be exactly 16 bytes (32 hex characters)")
    return raw


def encrypt_bytes(plain: bytes, key: bytes, iv: bytes | None = None) -> bytes:
    if len(key) != 16:
        raise ValueError("key must be 16 bytes")
    actual_iv = secrets.token_bytes(IV_SIZE) if iv is None else iv
    if len(actual_iv) != IV_SIZE:
        raise ValueError("iv must be 16 bytes")
    padder = padding.PKCS7(128).padder()
    padded = padder.update(plain) + padder.finalize()
    encryptor = Cipher(algorithms.AES(key), modes.CBC(actual_iv)).encryptor()
    ciphertext = encryptor.update(padded) + encryptor.finalize()
    return MAGIC + actual_iv + ciphertext


def decrypt_bytes(encoded: bytes, key: bytes) -> bytes:
    if len(key) != 16:
        raise ValueError("key must be 16 bytes")
    if len(encoded) < HEADER_SIZE or encoded[:len(MAGIC)] != MAGIC:
        raise ValueError("Invalid ITOPEN01 header")
    iv = encoded[len(MAGIC):HEADER_SIZE]
    ciphertext = encoded[HEADER_SIZE:]
    if len(ciphertext) == 0 or len(ciphertext) % 16 != 0:
        raise ValueError("Invalid ITOPEN01 ciphertext length")
    decryptor = Cipher(algorithms.AES(key), modes.CBC(iv)).decryptor()
    padded = decryptor.update(ciphertext) + decryptor.finalize()
    unpadder = padding.PKCS7(128).unpadder()
    return unpadder.update(padded) + unpadder.finalize()


def encrypt_pack(source: Path, destination: Path, key: bytes) -> int:
    count = 0
    destination.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(destination, "w", compression=zipfile.ZIP_STORED) as out_zip:
        if source.is_dir():
            for item in sorted(source.rglob("*")):
                if not item.is_file():
                    continue
                rel = item.relative_to(source).as_posix()
                data = item.read_bytes()
                if Path(rel).name.lower() in PLAIN_MANIFESTS:
                    out_zip.writestr(rel, data, compress_type=zipfile.ZIP_DEFLATED)
                else:
                    out_zip.writestr(rel, encrypt_bytes(data, key))
                    count += 1
        elif source.is_file():
            with zipfile.ZipFile(source, "r") as in_zip:
                for info in in_zip.infolist():
                    if info.is_dir():
                        continue
                    data = in_zip.read(info)
                    if Path(info.filename).name.lower() in PLAIN_MANIFESTS:
                        out_zip.writestr(info.filename, data, compress_type=zipfile.ZIP_DEFLATED)
                    else:
                        out_zip.writestr(info.filename, encrypt_bytes(data, key))
                        count += 1
        else:
            raise FileNotFoundError(f"Input path does not exist: {source}")
    return count


def main() -> None:
    parser = argparse.ArgumentParser(description="Infinite-Texture Open Edition AES-128 resource pack cipher tool")
    parser.add_argument("--key", default=DEFAULT_KEY_HEX, help="32-char hex AES-128 key (defaults to built-in open key)")
    sub = parser.add_subparsers(dest="command", required=True)

    enc_file = sub.add_parser("encrypt-file", help="Encrypt a single file or archive into ITOPEN01 format")
    enc_file.add_argument("input", type=Path)
    enc_file.add_argument("output", type=Path)

    dec_file = sub.add_parser("decrypt-file", help="Decrypt an ITOPEN01 file")
    dec_file.add_argument("input", type=Path)
    dec_file.add_argument("output", type=Path)

    enc_pack = sub.add_parser("encrypt-pack", help="Encrypt all resource files inside a pack folder or ZIP")
    enc_pack.add_argument("input", type=Path, help="Source resource pack directory or plain .zip/.mcpack")
    enc_pack.add_argument("output", type=Path, help="Output .zip pack with encrypted in-memory resource files")

    args = parser.parse_args()
    key = parse_key(args.key)

    if args.command == "encrypt-file":
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(encrypt_bytes(args.input.read_bytes(), key))
        print(f"Encrypted {args.input} -> {args.output}")
    elif args.command == "decrypt-file":
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(decrypt_bytes(args.input.read_bytes(), key))
        print(f"Decrypted {args.input} -> {args.output}")
    elif args.command == "encrypt-pack":
        encrypted_count = encrypt_pack(args.input, args.output, key)
        print(f"Encrypted {encrypted_count} pack assets -> {args.output}")


if __name__ == "__main__":
    main()
