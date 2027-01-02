#!/usr/bin/env python3
"""
Cross-platform SQLite database reassembler for BopCore.

Verifies manifest.json, all chunk filenames/sizes/SHA-256 hashes, reconstructs into
a temporary file, verifies total size, full SHA-256, SQLite PRAGMA integrity_check,
PRAGMA foreign_key_check, and schema version, then atomically replaces the destination.

Usage:
    python scripts/db/assemble_database.py
    python scripts/db/assemble_database.py --verify
    python scripts/db/assemble_database.py --output path/to/components.sqlite
    python scripts/db/assemble_database.py --if-missing
"""

import argparse
import hashlib
import json
import os
import sqlite3
import sys
import tempfile
from pathlib import Path

DEFAULT_CHUNKS_DIR = Path("component_database/chunks")
DEFAULT_OUTPUT = Path("component_database/components.sqlite")
EXPECTED_SCHEMA_PREFIX = "2."
BUFFER_SIZE = 4 * 1024 * 1024


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            buf = f.read(BUFFER_SIZE)
            if not buf:
                break
            h.update(buf)
    return h.hexdigest()


def verify_sqlite(db_path: Path, expected_schema: str | None = None) -> tuple[str, int, str]:
    con = sqlite3.connect(str(db_path))
    try:
        ic = con.execute("PRAGMA integrity_check").fetchone()[0]
        fk_issues = len(con.execute("PRAGMA foreign_key_check").fetchall())
        ver = "unknown"
        try:
            row = con.execute(
                "SELECT version FROM db_schema_migrations ORDER BY applied_at DESC LIMIT 1"
            ).fetchone()
            if row:
                ver = row[0]
        except Exception:
            pass
        if expected_schema and ver != expected_schema:
            raise ValueError(f"Schema version mismatch: got '{ver}', expected '{expected_schema}'")
        return ic, fk_issues, ver
    finally:
        con.close()


def assemble(chunks_dir: Path, output_path: Path, verify_only: bool = False, if_missing: bool = False) -> dict:
    manifest_path = chunks_dir / "manifest.json"
    if not manifest_path.exists():
        raise FileNotFoundError(f"Manifest not found at {manifest_path}")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))

    schema_ver = manifest.get("schema_version", "")
    if EXPECTED_SCHEMA_PREFIX and not schema_ver.startswith(EXPECTED_SCHEMA_PREFIX):
        raise ValueError(f"Incompatible manifest schema version '{schema_ver}' (expected {EXPECTED_SCHEMA_PREFIX}*)")

    expected_chunks = manifest["chunks"]
    expected_names = [c["filename"] for c in expected_chunks]
    if len(expected_names) != len(set(expected_names)):
        raise ValueError("Duplicate chunk filenames found in manifest.json")

    # Check for missing chunks and unexpected extra chunk files
    prefix = f"{manifest['database_filename']}.part"
    actual_part_files = {p.name for p in chunks_dir.glob(f"{prefix}*")}
    missing = [n for n in expected_names if not (chunks_dir / n).exists()]
    if missing:
        raise FileNotFoundError(f"Missing required chunk(s): {', '.join(missing)}")
    extra = sorted(actual_part_files - set(expected_names))
    if extra:
        raise ValueError(f"Unexpected extra chunk file(s) not in manifest: {', '.join(extra)}")

    if if_missing and output_path.exists():
        actual_sha = sha256_file(output_path)
        if actual_sha == manifest["full_sha256"]:
            ic, fk, ver = verify_sqlite(output_path, schema_ver)
            if ic == "ok" and fk == 0:
                print(f"Database already present and verified: {output_path} (schema {ver}, sha256={actual_sha[:16]}...)")
                return manifest
        print(f"Existing database at {output_path} does not match manifest; skipping overwrite because --if-missing was requested without --force.")
        return manifest

    if verify_only:
        total = 0
        full_h = hashlib.sha256()
        for ch in expected_chunks:
            cp = chunks_dir / ch["filename"]
            if cp.stat().st_size != ch["size_bytes"]:
                raise ValueError(f"Chunk {ch['filename']} size mismatch: {cp.stat().st_size} != {ch['size_bytes']}")
            ch_h = hashlib.sha256()
            with cp.open("rb") as f:
                while True:
                    buf = f.read(BUFFER_SIZE)
                    if not buf:
                        break
                    ch_h.update(buf)
                    full_h.update(buf)
                    total += len(buf)
            if ch_h.hexdigest() != ch["sha256"]:
                raise ValueError(f"Chunk {ch['filename']} SHA-256 mismatch")
        if total != manifest["original_size_bytes"]:
            raise ValueError(f"Total chunk size mismatch: {total} != {manifest['original_size_bytes']}")
        if full_h.hexdigest() != manifest["full_sha256"]:
            raise ValueError("Combined chunks SHA-256 mismatch")
        if output_path.exists():
            out_sha = sha256_file(output_path)
            if out_sha != manifest["full_sha256"]:
                raise ValueError(f"Destination DB {output_path} SHA-256 mismatch against manifest")
            ic, fk, ver = verify_sqlite(output_path, schema_ver)
            if ic != "ok" or fk != 0:
                raise ValueError(f"Destination DB check failed: integrity={ic}, fk_issues={fk}")
            print(f"Verified chunks AND destination DB {output_path}: OK (schema {ver}, {total:,d} bytes, sha256={out_sha[:16]}...)")
        else:
            print(f"Verified {len(expected_chunks)} chunk(s): OK ({total:,d} bytes, sha256={full_h.hexdigest()[:16]}...)")
        return manifest

    # Reassemble into a temporary file in the destination directory for atomic replace
    output_path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=".assemble_", suffix=".sqlite.tmp", dir=str(output_path.parent))
    os.close(fd)
    tmp_path = Path(tmp_name)
    try:
        total = 0
        full_h = hashlib.sha256()
        with tmp_path.open("wb") as dst:
            for ch in expected_chunks:
                cp = chunks_dir / ch["filename"]
                if cp.stat().st_size != ch["size_bytes"]:
                    raise ValueError(f"Chunk {ch['filename']} size mismatch: {cp.stat().st_size} != {ch['size_bytes']}")
                ch_h = hashlib.sha256()
                with cp.open("rb") as src:
                    while True:
                        buf = src.read(BUFFER_SIZE)
                        if not buf:
                            break
                        dst.write(buf)
                        ch_h.update(buf)
                        full_h.update(buf)
                        total += len(buf)
                if ch_h.hexdigest() != ch["sha256"]:
                    raise ValueError(f"Chunk {ch['filename']} SHA-256 mismatch")

        if total != manifest["original_size_bytes"]:
            raise ValueError(f"Reconstructed size mismatch: {total} != {manifest['original_size_bytes']}")
        if full_h.hexdigest() != manifest["full_sha256"]:
            raise ValueError("Reconstructed full SHA-256 mismatch")

        ic, fk, ver = verify_sqlite(tmp_path, schema_ver)
        if ic != "ok":
            raise ValueError(f"SQLite integrity_check failed: {ic}")
        if fk != 0:
            raise ValueError(f"SQLite foreign_key_check failed: {fk} issue(s)")

        os.replace(str(tmp_path), str(output_path))
        print(f"Assembled and verified: {output_path} ({total:,d} bytes, schema {ver}, {len(expected_chunks)} chunk(s), sha256={full_h.hexdigest()[:16]}...)")
        return manifest
    except Exception:
        if tmp_path.exists():
            tmp_path.unlink(missing_ok=True)
        raise


def main() -> int:
    ap = argparse.ArgumentParser(description="Reassemble BopCore SQLite database from GitHub-compatible binary chunks.")
    ap.add_argument("--chunks-dir", type=Path, default=DEFAULT_CHUNKS_DIR, help="Directory containing manifest.json and chunks")
    ap.add_argument("--output", type=Path, default=DEFAULT_OUTPUT, help="Destination SQLite database path")
    ap.add_argument("--verify", action="store_true", help="Verify chunks (and output DB if present) without rewriting")
    ap.add_argument("--if-missing", action="store_true", help="Only assemble if output DB does not already exist")
    args = ap.parse_args()

    try:
        assemble(args.chunks_dir, args.output, verify_only=args.verify, if_missing=args.if_missing)
        return 0
    except Exception as e:
        print(f"ERROR: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())

