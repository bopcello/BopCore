#!/usr/bin/env python3
"""
Tests for BopCore GitHub-compatible SQLite database chunking & reassembly:
  1. Multi-chunk split with small chunk size (e.g. 200 KB) produces multiple sequential chunks
  2. Reassembly reproduces the source SQLite database byte-for-byte (SHA-256 identical)
  3. Missing chunk raises FileNotFoundError
  4. Corrupted chunk raises ValueError (SHA-256 mismatch)
  5. Production chunks in component_database/chunks/ match manifest.json and pass integrity/FK/quality gates
"""

import shutil
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts" / "db"))

import split_database
import assemble_database
import prepare_database_release

DB_PATH = ROOT / "component_database" / "components.sqlite"
CHUNKS_DIR = ROOT / "component_database" / "chunks"


def test_multichunk_roundtrip_and_failure_modes():
    assert DB_PATH.exists(), f"Database missing: {DB_PATH}"
    orig_sha = split_database.sha256_file(DB_PATH)

    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = Path(tmp)
        cdir = tmp_path / "chunks"
        out_db = tmp_path / "reconstructed.sqlite"

        # Split with a small max chunk size (200 KB) to test arbitrary multi-chunk handling
        manifest = split_database.split_database(DB_PATH, cdir, chunk_size=200_000, force=True)
        assert manifest["chunk_count"] >= 2, f"Expected multi-chunk split, got {manifest['chunk_count']}"

        # Reassemble into fresh path and verify byte-for-byte identity
        assemble_database.assemble(cdir, out_db)
        assert split_database.sha256_file(out_db) == orig_sha, "Reassembled DB SHA-256 mismatch!"

        # Missing chunk must fail clearly
        first_chunk = cdir / manifest["chunks"][0]["filename"]
        saved_bytes = first_chunk.read_bytes()
        first_chunk.unlink()
        try:
            assemble_database.assemble(cdir, tmp_path / "fail_missing.sqlite")
            raise AssertionError("Expected FileNotFoundError on missing chunk")
        except FileNotFoundError:
            pass

        # Corrupted chunk must fail SHA-256 check
        corrupted = bytearray(saved_bytes)
        corrupted[0] ^= 0xFF
        first_chunk.write_bytes(bytes(corrupted))
        try:
            assemble_database.assemble(cdir, tmp_path / "fail_corrupt.sqlite")
            raise AssertionError("Expected ValueError on corrupted chunk")
        except ValueError:
            pass

    print("[PASS] Multi-chunk roundtrip, byte-for-byte SHA-256, missing-chunk, and corrupt-chunk tests")


def test_production_chunks_and_quality_gates():
    assert (CHUNKS_DIR / "manifest.json").exists(), "Production manifest.json missing"
    with tempfile.TemporaryDirectory() as tmp:
        out_db = Path(tmp) / "components.sqlite"
        m = assemble_database.assemble(CHUNKS_DIR, out_db)
        rec_sha = split_database.sha256_file(out_db)
        assert rec_sha == m["full_sha256"], "Production reconstruction SHA-256 mismatch"
        if DB_PATH.exists():
            assert rec_sha == split_database.sha256_file(DB_PATH), "Reconstructed DB differs from active DB"
        prepare_database_release.validate_quality_gates(out_db)
    print(f"[PASS] Production chunks verified ({m['chunk_count']} chunk(s), schema {m['schema_version']}, sha256={rec_sha[:16]}...)")


if __name__ == "__main__":
    test_multichunk_roundtrip_and_failure_modes()
    test_production_chunks_and_quality_gates()
    print("\nALL DATABASE CHUNKING & QUALITY-GATE TESTS PASSED.")

