#!/usr/bin/env python3
"""Offline self-patcher & SignApk verifier for Shanling M0 Pro update.bin.

Lets owners patch ONLY rootfs (system.ubi -> update005..update043) using their
OWN legally obtained stock firmware package. Never redistributes firmware or keys.

Safety invariants:
  - Refuses to write directly onto /Volumes/* or mounted SD cards.
  - Copies update000..update004 (device.xml, update.xml, uboot, xImage) untouched.
  - Preserves firmware_v0.info formatting and updates firmware_v0.tar.gz MD5.
  - Verifies otacert SHA-256 against the public AOSP testkey fingerprint before signing.

Example (dry-run check only):
  python3 tools/patch_update_bin.py --ref update.bin --ubi system_mod.ubi

Example (emit signed update_m0pro_ui.bin):
  python3 tools/patch_update_bin.py \
      --ref update.bin --ubi system_mod.ubi \
      --pk8 testkey.pk8 --x509 testkey.x509.pem \
      --out ./update_m0pro_ui.bin
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import io
import pathlib
import subprocess
import sys
import tarfile
import tempfile
import xml.etree.ElementTree as ET
import zipfile

# Public Android AOSP testkey certificate (2016-2044) used by stock M0 Pro update zips.
EXPECTED_OTACERT_SHA256 = "b5cd4d0f95d7c280442ac03c10da5172b0ffeb5066b6f5e824e8256518493e2f"
FIRST_SYS_ZIP_IDX = 5


def sha1_b64(data: bytes) -> str:
    return base64.b64encode(hashlib.sha1(data).digest()).decode("ascii")


def build_manifest_and_sf(entry_name: str, payload: bytes) -> tuple[bytes, bytes]:
    """Generate Android SignApk MANIFEST.MF and CERT.SF bytes (CRLF)."""
    manifest = (
        "Manifest-Version: 1.0\r\n"
        "Created-By: 1.0 (Android SignApk)\r\n"
        "\r\n"
        f"Name: {entry_name}\r\n"
        f"SHA1-Digest: {sha1_b64(payload)}\r\n"
        "\r\n"
    ).encode("utf-8")
    entry_block = f"Name: {entry_name}\r\nSHA1-Digest: {sha1_b64(payload)}\r\n\r\n".encode("utf-8")
    sf = (
        "Signature-Version: 1.0\r\n"
        "Created-By: 1.0 (Android SignApk)\r\n"
        f"SHA1-Digest-Manifest: {sha1_b64(manifest)}\r\n"
        "\r\n"
        f"Name: {entry_name}\r\n"
        f"SHA1-Digest: {sha1_b64(entry_block)}\r\n"
        "\r\n"
    ).encode("utf-8")
    return manifest, sf


def sign_zip_openssl(
    entry_name: str,
    payload: bytes,
    pk8_path: pathlib.Path,
    x509_path: pathlib.Path,
) -> bytes:
    """Create a SignApk-compatible zip using openssl cms (DER, SHA-1, noattr)."""
    manifest, sf = build_manifest_and_sf(entry_name, payload)
    otacert = x509_path.read_bytes()
    with tempfile.TemporaryDirectory() as td:
        sf_file = pathlib.Path(td) / "CERT.SF"
        rsa_file = pathlib.Path(td) / "CERT.RSA"
        sf_file.write_bytes(sf)
        subprocess.run(
            [
                "openssl", "cms", "-sign",
                "-in", str(sf_file),
                "-signer", str(x509_path),
                "-inkey", str(pk8_path),
                "-outform", "DER",
                "-noattr",
                "-nodetach",
                "-md", "sha1",
                "-out", str(rsa_file),
            ],
            check=True,
        )
        cert_rsa = rsa_file.read_bytes()

    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.writestr(entry_name, payload)
        zf.writestr("META-INF/MANIFEST.MF", manifest)
        zf.writestr("META-INF/CERT.SF", sf)
        zf.writestr("META-INF/CERT.RSA", cert_rsa)
        zf.writestr("META-INF/com/android/otacert", otacert)
    return buf.getvalue()


def main() -> int:
    ap = argparse.ArgumentParser(description="Patch Shanling M0 Pro update.bin rootfs locally.")
    ap.add_argument("--ref", required=True, help="Path to your stock M0 Pro update.bin")
    ap.add_argument("--ubi", required=True, help="Path to rebuilt system_mod.ubi")
    ap.add_argument("--pk8", default="", help="Optional AOSP testkey.pk8 for signing")
    ap.add_argument("--x509", default="", help="Optional AOSP testkey.x509.pem for signing")
    ap.add_argument("--out", default="", help="Output path for signed update.bin (omit for dry-run)")
    args = ap.parse_args()

    ref_path = pathlib.Path(args.ref)
    ubi_path = pathlib.Path(args.ubi)
    if not ref_path.exists() or not ubi_path.exists():
        print(f"ERROR: missing --ref ({ref_path}) or --ubi ({ubi_path})", file=sys.stderr)
        return 1

    if args.out and str(pathlib.Path(args.out).resolve()).startswith("/Volumes/"):
        print("ERROR: refusing to write update.bin directly onto /Volumes/*", file=sys.stderr)
        return 2

    with tarfile.open(ref_path, "r:") as outer:
        ref_info_raw = outer.extractfile("firmware_v0.info").read()
        ref_info = ref_info_raw.decode("utf-8", "replace")
        inner_bytes = outer.extractfile("firmware_v0.tar.gz").read()
        ref_inner_md5 = hashlib.md5(inner_bytes).hexdigest()

    with tarfile.open(fileobj=io.BytesIO(inner_bytes), mode="r:*") as inner:
        inner_members = inner.getmembers()
        z0 = zipfile.ZipFile(io.BytesIO(inner.extractfile("recovery-update/nand/update000.zip").read()))
        ref_otacert = z0.read("META-INF/com/android/otacert")
        ref_sha256 = hashlib.sha256(ref_otacert).hexdigest()
        update_xml = z0.read("update000/update.xml").decode("utf-8")
        root = ET.fromstring(update_xml)
        sys_img = next((i for i in root.findall("./imagelist/image") if i.findtext("name") == "system.ubi"), None)
        if sys_img is None:
            print("ERROR: system.ubi missing from update.xml", file=sys.stderr)
            return 1
        expected_sz = int(sys_img.findtext("size"))
        expected_chunks = int(sys_img.findtext("./updatemode/chunkcount"))
        expected_chunk_sz = int(sys_img.findtext("./updatemode/chunksize"))

        kept_data: dict[str, bytes] = {}
        for i in range(FIRST_SYS_ZIP_IDX):
            nm = f"recovery-update/nand/update{i:03d}.zip"
            kept_data[nm] = inner.extractfile(nm).read()

        z5 = zipfile.ZipFile(io.BytesIO(inner.extractfile("recovery-update/nand/update005.zip").read()))
        orig_c1 = z5.read("update005/system.ubi_001")
        orig_man = z5.read("META-INF/MANIFEST.MF")

    ubi_data = ubi_path.read_bytes()
    if len(ubi_data) != expected_sz:
        print(f"ERROR: system_mod.ubi size {len(ubi_data):,} B != expected {expected_sz:,} B", file=sys.stderr)
        return 1
    chunks = [ubi_data[i : i + expected_chunk_sz] for i in range(0, len(ubi_data), expected_chunk_sz)]
    if len(chunks) != expected_chunks:
        print(f"ERROR: chunk count {len(chunks)} != expected {expected_chunks}", file=sys.stderr)
        return 1

    gen_man, _ = build_manifest_and_sf("update005/system.ubi_001", orig_c1)
    print("=== M0 Pro update.bin Local Patcher ===")
    print(f"Stock package     : {ref_path.name}")
    print(f"otacert SHA-256   : {ref_sha256} (match={ref_sha256 == EXPECTED_OTACERT_SHA256})")
    print(f"Target UBIFS      : {ubi_path.name} ({len(ubi_data):,} B)")
    print(f"Chunk layout      : {len(chunks)} x {expected_chunk_sz:,} B (last={len(chunks[-1]):,} B)")
    print(f"MANIFEST.MF match : {gen_man == orig_man}")

    ok = (ref_sha256 == EXPECTED_OTACERT_SHA256) and (gen_man == orig_man)
    if not ok:
        print("[FAIL] reference package layout/certificate mismatch", file=sys.stderr)
        return 1

    if not args.out:
        print("\n[DRY-RUN PASS] Pass --pk8, --x509, and --out to write a signed update.bin.")
        return 0

    if not (args.pk8 and args.x509):
        print("ERROR: --out requires both --pk8 and --x509", file=sys.stderr)
        return 3

    pk8_p, x509_p = pathlib.Path(args.pk8), pathlib.Path(args.x509)
    key_sha256 = hashlib.sha256(x509_p.read_bytes()).hexdigest()
    if key_sha256 != EXPECTED_OTACERT_SHA256:
        print(f"ERROR: provided cert SHA-256 ({key_sha256}) != expected ({EXPECTED_OTACERT_SHA256})", file=sys.stderr)
        return 3

    # Build new firmware_v0.tar.gz replacing only update005..update043
    replaced_map: dict[str, bytes] = {}
    for idx, chunk in enumerate(chunks):
        zidx = FIRST_SYS_ZIP_IDX + idx
        zip_name = f"recovery-update/nand/update{zidx:03d}.zip"
        entry_name = f"update{zidx:03d}/system.ubi_{idx + 1:03d}"
        replaced_map[zip_name] = sign_zip_openssl(entry_name, chunk, pk8_p, x509_p)

    inner_buf = io.BytesIO()
    with tarfile.open(fileobj=inner_buf, mode="w:gz") as out_inner:
        for m in inner_members:
            if m.name in replaced_map:
                data = replaced_map[m.name]
                ti = tarfile.TarInfo(name=m.name)
                ti.size = len(data)
                ti.mode = m.mode
                out_inner.addfile(ti, io.BytesIO(data))
            elif m.name in kept_data:
                data = kept_data[m.name]
                ti = tarfile.TarInfo(name=m.name)
                ti.size = len(data)
                ti.mode = m.mode
                out_inner.addfile(ti, io.BytesIO(data))
            else:
                ti = tarfile.TarInfo(name=m.name)
                ti.type = m.type
                ti.mode = m.mode
                out_inner.addfile(ti)

    new_inner_bytes = inner_buf.getvalue()
    new_md5 = hashlib.md5(new_inner_bytes).hexdigest()
    new_info_bytes = ref_info.replace(ref_inner_md5, new_md5).encode("utf-8")

    out_path = pathlib.Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with tarfile.open(out_path, "w:") as out_outer:
        for nm, blob in (("firmware_v0.info", new_info_bytes), ("firmware_v0.tar.gz", new_inner_bytes)):
            ti = tarfile.TarInfo(name=nm)
            ti.size = len(blob)
            ti.mode = 0o644
            out_outer.addfile(ti, io.BytesIO(blob))

    print(f"\n[DONE] Wrote {out_path} ({out_path.stat().st_size:,} B)")
    print(f"       inner MD5: {new_md5}")
    print("       SHA-256  :", hashlib.sha256(out_path.read_bytes()).hexdigest())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
