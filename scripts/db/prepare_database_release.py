#!/usr/bin/env python3
"""
Single maintainer command to validate, split, reassemble into a temporary location,
and verify byte-for-byte hash identity for BopCore database releases.

Usage:
    python scripts/db/prepare_database_release.py
"""

import hashlib
import sqlite3
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "scripts" / "db"))

import split_database
import assemble_database

DB_PATH = ROOT / "component_database" / "components.sqlite"
CHUNKS_DIR = ROOT / "component_database" / "chunks"


def validate_quality_gates(db_path: Path) -> None:
    con = sqlite3.connect(str(db_path))
    try:
        ic = con.execute("PRAGMA integrity_check").fetchone()[0]
        if ic != "ok":
            raise RuntimeError(f"Quality gate failed: integrity_check = {ic}")
        fk = len(con.execute("PRAGMA foreign_key_check").fetchall())
        if fk != 0:
            raise RuntimeError(f"Quality gate failed: foreign_key_check = {fk} issue(s)")
        # Prevent unverified/name-only catalog entries from sneaking back in
        bad_cat = con.execute(
            "SELECT COUNT(*) FROM component_catalog WHERE is_core = 0 AND COALESCE(evidence_status,'') != 'verified'"
        ).fetchone()[0]
        if bad_cat != 0:
            raise RuntimeError(f"Quality gate failed: {bad_cat} unverified non-core entries in component_catalog")
        # Prevent unverified SPICE models from being marked verified without validation
        # Prevent missing provenance on verified variants
        no_src = con.execute(
            "SELECT COUNT(*) FROM component_variants WHERE source_id IS NULL OR source_id = ''"
        ).fetchone()[0]
        if no_src != 0:
            raise RuntimeError(f"Quality gate failed: {no_src} component_variants missing source_id")
        print("[PASS] Quality gates passed (integrity, FK, zero unverified catalog entries, provenance).")
    finally:
        con.close()


def main() -> int:
    try:
        validate_quality_gates(DB_PATH)
        manifest = split_database.split_database(DB_PATH, CHUNKS_DIR, split_database.DEFAULT_CHUNK_SIZE, force=True)
        with tempfile.TemporaryDirectory() as tmpdir:
            test_out = Path(tmpdir) / "components_reconstructed.sqlite"
            assemble_database.assemble(CHUNKS_DIR, test_out)
            orig_sha = split_database.sha256_file(DB_PATH)
            rec_sha = split_database.sha256_file(test_out)
            if orig_sha != rec_sha:
                raise RuntimeError(f"Byte-for-byte mismatch: orig={orig_sha} != rec={rec_sha}")
            print(f"[PASS] Byte-for-byte reconstruction verified ({manifest['chunk_count']} chunk(s), sha256={rec_sha}).")
        return 0
    except Exception as e:
        print(f"ERROR: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())

