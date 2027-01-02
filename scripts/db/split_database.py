#!/usr/bin/env python3
"""
Cross-platform streaming binary SQLite database splitter for GitHub compatibility.

Splits a SQLite database into sequential raw binary chunks (default max 90,000,000 bytes,
well under GitHub's 100 MiB hard limit) and writes manifest.json with per-chunk and
full-file SHA-256 checksums, schema version, and exact byte sizes.

Usage:
    python scripts/db/split_database.py
    python scripts/db/split_database.py --input path/to/db.sqlite --output-dir path/to/chunks --chunk-size 90000000
    python scripts/db/split_database.py --verify-only
"""

import argparse
import hashlib
import json
import sqlite3
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path

DEFAULT_INPUT = Path("component_database/components.sqlite")
DEFAULT_OUTPUT_DIR = Path("component_database/chunks")
DEFAULT_CHUNK_SIZE = 90_000_000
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


def get_schema_version(db_path: Path) -> str:
    con = sqlite3.connect(str(db_path))
    try:
        ic = con.execute("PRAGMA integrity_check").fetchone()[0]
        if ic != "ok":
            raise RuntimeError(f"Source SQLite failed integrity_check: {ic}")
        try:
            row = con.execute(
                "SELECT version FROM db_schema_migrations ORDER BY applied_at DESC LIMIT 1"
            ).fetchone()
            return row[0] if row else "unknown"
        except Exception:
            return "unknown"
    finally:
        con.close()


def verify_chunks_against_manifest(output_dir: Path, source_path: Path | None = None) -> dict:
    manifest_path = output_dir / "manifest.json"
    if not manifest_path.exists():
        raise FileNotFoundError(f"Manifest not found: {manifest_path}")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    chunks = manifest["chunks"]
    total = 0
    full_hash = hashlib.sha256()
    for ch in chunks:
        cpath = output_dir / ch["filename"]
        if not cpath.exists():
            raise FileNotFoundError(f"Missing chunk: {cpath}")
        actual_size = cpath.stat().st_size
        if actual_size != ch["size_bytes"]:
            raise ValueError(f"Chunk {ch['filename']} size mismatch: {actual_size} != {ch['size_bytes']}")
        h = hashlib.sha256()
        with cpath.open("rb") as f:
            while True:
                buf = f.read(BUFFER_SIZE)
                if not buf:
                    break
                h.update(buf)
                full_hash.update(buf)
                total += len(buf)
        if h.hexdigest() != ch["sha256"]:
            raise ValueError(f"Chunk {ch['filename']} SHA-256 mismatch!")
    if total != manifest["original_size_bytes"]:
        raise ValueError(f"Reconstructed size mismatch: {total} != {manifest['original_size_bytes']}")
    if full_hash.hexdigest() != manifest["full_sha256"]:
        raise ValueError("Reconstructed full SHA-256 mismatch!")
    if source_path is not None and source_path.exists():
        src_sha = sha256_file(source_path)
        if src_sha != manifest["full_sha256"]:
            raise ValueError(f"Source DB SHA-256 ({src_sha}) != manifest ({manifest['full_sha256']})")
    return manifest


def split_database(input_path: Path, output_dir: Path, chunk_size: int, force: bool = False) -> dict:
    if not input_path.exists():
        raise FileNotFoundError(f"Input database not found: {input_path}")
    if chunk_size <= 0:
        raise ValueError("chunk_size must be positive")

    schema_version = get_schema_version(input_path)
    original_size = input_path.stat().st_size

    output_dir.mkdir(parents=True, exist_ok=True)
    manifest_path = output_dir / "manifest.json"
    if manifest_path.exists() and not force:
        print(f"WARNING: Existing manifest found at {manifest_path}. Overwriting chunks (use --verify-only to check without modifying).")

    # Remove old chunk files matching this db filename
    prefix = f"{input_path.name}.part"
    for old in output_dir.glob(f"{prefix}*"):
        old.unlink()

    full_hash = hashlib.sha256()
    chunks_meta = []
    idx = 0
    with input_path.open("rb") as src:
        while True:
            remaining = chunk_size
            chunk_name = f"{prefix}{idx:03d}"
            chunk_path = output_dir / chunk_name
            ch_hash = hashlib.sha256()
            ch_size = 0
            while remaining > 0:
                buf = src.read(min(BUFFER_SIZE, remaining))
                if not buf:
                    break
                if ch_size == 0:
                    out = chunk_path.open("wb")
                out.write(buf)
                ch_hash.update(buf)
                full_hash.update(buf)
                ch_size += len(buf)
                remaining -= len(buf)
            if ch_size == 0:
                break
            out.close()
            chunks_meta.append({
                "index": idx,
                "filename": chunk_name,
                "size_bytes": ch_size,
                "sha256": ch_hash.hexdigest(),
            })
            idx += 1

    # Always guarantee at least 1 chunk record for non-empty DB
    if not chunks_meta:
        raise RuntimeError("No data read from input database.")

    manifest = {
        "database_filename": input_path.name,
        "schema_version": schema_version,
        "required_migration_version": schema_version,
        "generation_id": f"bopcore-db-v{schema_version}-{datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ')}",
        "created_at": datetime.now(timezone.utc).isoformat(),
        "original_size_bytes": original_size,
        "max_chunk_size_bytes": chunk_size,
        "chunk_count": len(chunks_meta),
        "full_sha256": full_hash.hexdigest(),
        "chunks": chunks_meta,
    }
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")

    # Verify byte-for-byte reproduction
    verify_chunks_against_manifest(output_dir, input_path)
    print(f"Split complete: {input_path.name} ({original_size:,d} bytes) -> {len(chunks_meta)} chunk(s) in {output_dir}")
    for c in chunks_meta:
        print(f"  {c['filename']:35s} {c['size_bytes']:>12,d} bytes  sha256={c['sha256'][:16]}...")
    print(f"  FULL SHA-256: {manifest['full_sha256']}")
    return manifest


def main() -> int:
    ap = argparse.ArgumentParser(description="Split SQLite database into GitHub-compatible binary chunks.")
    ap.add_argument("--input", type=Path, default=DEFAULT_INPUT, help="Input SQLite database path")
    ap.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT_DIR, help="Output directory for chunks & manifest.json")
    ap.add_argument("--chunk-size", type=int, default=DEFAULT_CHUNK_SIZE, help="Maximum bytes per chunk (default: 90000000)")
    ap.add_argument("--verify-only", action="store_true", help="Verify existing chunks against manifest.json without modifying")
    ap.add_argument("--force", action="store_true", help="Overwrite existing chunks without warning")
    args = ap.parse_args()

    try:
        if args.verify_only:
            m = verify_chunks_against_manifest(args.output_dir, args.input if args.input.exists() else None)
            print(f"Verified {m['chunk_count']} chunk(s) matching full SHA-256 {m['full_sha256']} (schema {m['schema_version']}).")
            return 0
        split_database(args.input, args.output_dir, args.chunk_size, force=args.force)
        return 0
    except Exception as e:
        print(f"ERROR: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())

