#!/usr/bin/env python3
"""
Comprehensive v2 database test suite (Spec §4.2, §7.1, §8, §9, §11, §12).

Tests:
  1. Every schema CHECK constraint (negative tests that MUST fail)
  2. Derived `conflict` view + supersession resolution
  3. Model `safe` gate (rejects .control, absolute paths, ..)
  4. Reproducible build (two fresh builds produce identical logical_content_hash)
  5. Golden look-alike separation (1N4148 != 1N4148W, IRFZ44NPbF != IRFZ44NS)
  6. Manifest, SHA-256, schema version, and licence redistributability checks
  7. Coverage-by-tier report (replaces row-count assertions per Spec §12)
"""

import sqlite3
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts" / "db"))
import build_v2


def expect_constraint_fail(con, label: str, sql: str, params=()):
    try:
        con.execute(sql, params)
    except sqlite3.IntegrityError:
        return
    raise AssertionError(f"Expected IntegrityError for: {label}")


def test_schema_constraints():
    schema = (ROOT / "source" / "schema" / "v2_core.sql").read_text(encoding="utf-8")
    con = sqlite3.connect(":memory:")
    con.execute("PRAGMA foreign_keys = ON")
    con.executescript(schema)

    con.execute("INSERT INTO license VALUES ('MIT', 1, 'MIT')")
    con.execute("INSERT INTO manufacturer (name) VALUES ('TestMfg')")
    con.execute("INSERT INTO package (code) VALUES ('TO-220AB')")
    con.execute("INSERT INTO variant (manufacturer_id, mpn, mpn_norm, package_id) VALUES (1, 'TEST1', 'TEST1', 1)")
    con.execute("INSERT INTO document (sha256, kind, license_id) VALUES ('abc123', 'datasheet', 'MIT')")
    con.execute("INSERT INTO quantity VALUES ('p_diss', 'W', 'Power')")
    con.execute("INSERT INTO condition_set (signature) VALUES ('')")
    con.execute("INSERT INTO thermal_network (variant_id, topology, to_node, condition_set_id, document_id) VALUES (1, 'foster', 'case', 1, 1)")
    con.execute("INSERT INTO model (sha256, language, encrypted, license_id) VALUES ('m1', 'ngspice', 0, 'MIT')")

    # 1. Published fact with no value MUST fail
    expect_constraint_fail(
        con, "published with no value",
        "INSERT INTO fact (quantity_id, rating_class, status, condition_set_id, tier, method) VALUES ('p_diss','abs_max','published',1,1,'imported')",
    )
    # 2. not_published with a value MUST fail
    expect_constraint_fail(
        con, "not_published with value",
        "INSERT INTO fact (quantity_id, rating_class, status, max_value, condition_set_id, tier, method) VALUES ('p_diss','abs_max','not_published',10.0,1,1,'imported')",
    )
    # 3. min > max MUST fail
    expect_constraint_fail(
        con, "min > max",
        "INSERT INTO fact (quantity_id, rating_class, status, min_value, max_value, condition_set_id, tier, method) VALUES ('p_diss','abs_max','published',10.0,5.0,1,1,'imported')",
    )
    # 4. typ > max MUST fail
    expect_constraint_fail(
        con, "typ > max",
        "INSERT INTO fact (quantity_id, rating_class, status, typ_value, max_value, condition_set_id, tier, method) VALUES ('p_diss','abs_max','published',12.0,10.0,1,1,'imported')",
    )
    # 5. typ < min MUST fail
    expect_constraint_fail(
        con, "typ < min",
        "INSERT INTO fact (quantity_id, rating_class, status, min_value, typ_value, condition_set_id, tier, method) VALUES ('p_diss','abs_max','published',5.0,3.0,1,1,'imported')",
    )
    # 6. tier 2 without document_id MUST fail
    expect_constraint_fail(
        con, "tier 2 without document_id",
        "INSERT INTO fact (quantity_id, rating_class, status, max_value, condition_set_id, tier, method, page) VALUES ('p_diss','abs_max','published',5.0,1,2,'manual',1)",
    )
    # 7. tier 2 without page MUST fail
    expect_constraint_fail(
        con, "tier 2 without page",
        "INSERT INTO fact (quantity_id, rating_class, status, max_value, condition_set_id, tier, method, document_id) VALUES ('p_diss','abs_max','published',5.0,1,2,'manual',1)",
    )
    # 8. tier 3 without reviewed_by MUST fail
    expect_constraint_fail(
        con, "tier 3 without reviewed_by",
        "INSERT INTO fact (quantity_id, rating_class, status, max_value, condition_set_id, tier, method, document_id, page) VALUES ('p_diss','abs_max','published',5.0,1,3,'manual',1,2)",
    )
    # 9. assumed_default above tier 0 MUST fail
    expect_constraint_fail(
        con, "assumed_default at tier 1",
        "INSERT INTO fact (quantity_id, rating_class, status, max_value, condition_set_id, tier, method) VALUES ('p_diss','abs_max','published',5.0,1,1,'assumed_default')",
    )
    # 10. condition_item with both num and text NULL MUST fail
    expect_constraint_fail(
        con, "condition_item both NULL",
        "INSERT INTO condition_item (condition_set_id, key, value_num, value_text) VALUES (1, 'k', NULL, NULL)",
    )
    # 11. condition_item with both num and text set MUST fail
    expect_constraint_fail(
        con, "condition_item both set",
        "INSERT INTO condition_item (condition_set_id, key, value_num, value_text) VALUES (1, 'k', 25.0, 'ambient')",
    )
    # 12. thermal_stage with R <= 0 MUST fail
    expect_constraint_fail(
        con, "thermal_stage r <= 0",
        "INSERT INTO thermal_stage (network_id, stage, r_k_per_w, c_j_per_k) VALUES (1, 1, 0.0, 1.0)",
    )
    # 13. thermal_stage with C <= 0 MUST fail
    expect_constraint_fail(
        con, "thermal_stage c <= 0",
        "INSERT INTO thermal_stage (network_id, stage, r_k_per_w, c_j_per_k) VALUES (1, 1, 1.0, -0.5)",
    )
    # 14. model_check pass without report_sha256 MUST fail
    expect_constraint_fail(
        con, "model_check pass without report_sha256",
        "INSERT INTO model_check (model_id, gate, simulator, sim_version, result, report_sha256) VALUES (1, 'safe', 'ngspice', '43', 'pass', NULL)",
    )
    # 15. duplicate (manufacturer_id, mpn) MUST fail
    expect_constraint_fail(
        con, "duplicate (manufacturer_id, mpn)",
        "INSERT INTO variant (manufacturer_id, mpn, mpn_norm, package_id) VALUES (1, 'TEST1', 'TEST1', 1)",
    )
    con.close()
    print("[PASS] All 15 v2 schema CHECK/UNIQUE constraints enforced.")


def test_conflict_view_and_supersession():
    schema = (ROOT / "source" / "schema" / "v2_core.sql").read_text(encoding="utf-8")
    con = sqlite3.connect(":memory:")
    con.execute("PRAGMA foreign_keys = ON")
    con.executescript(schema)

    con.execute("INSERT INTO license VALUES ('MIT', 1, 'MIT')")
    con.execute("INSERT INTO manufacturer (name) VALUES ('TestMfg')")
    con.execute("INSERT INTO variant (manufacturer_id, mpn, mpn_norm) VALUES (1, 'P1', 'P1')")
    con.execute("INSERT INTO document (sha256, kind, license_id) VALUES ('d1', 'datasheet', 'MIT')")
    con.execute("INSERT INTO quantity VALUES ('r_theta_ja', 'K/W', 'RthJA')")
    con.execute("INSERT INTO condition_set (signature) VALUES ('')")

    con.execute("INSERT INTO fact (quantity_id, rating_class, status, typ_value, condition_set_id, tier, method, document_id, page) VALUES ('r_theta_ja','thermal','published',62.0,1,2,'manual',1,1)")
    con.execute("INSERT INTO fact (quantity_id, rating_class, status, typ_value, condition_set_id, tier, method, document_id, page) VALUES ('r_theta_ja','thermal','published',65.0,1,2,'manual',1,2)")
    con.execute("INSERT INTO fact_applies (fact_id, variant_id) VALUES (1, 1)")
    con.execute("INSERT INTO fact_applies (fact_id, variant_id) VALUES (2, 1)")

    assert con.execute("SELECT COUNT(*) FROM conflict").fetchone()[0] == 1, "Conflict view should detect disagreement"

    # Supersede fact 1 with fact 2 -> conflict MUST vanish
    con.execute("UPDATE fact SET superseded_by = 2 WHERE fact_id = 1")
    assert con.execute("SELECT COUNT(*) FROM conflict").fetchone()[0] == 0, "Superseding must resolve conflict"
    con.close()
    print("[PASS] Derived conflict view and supersession verified.")


def test_model_safe_gate():
    ok, _ = build_v2.check_model_safe(".model D1N4148 D(IS=2.52n RS=0.568 N=1.752)")
    assert ok

    bad1, _ = build_v2.check_model_safe(".control\nshell rm -rf /\n.endc")
    assert not bad1

    bad2, _ = build_v2.check_model_safe(".include /etc/passwd")
    assert not bad2

    bad3, _ = build_v2.check_model_safe(".lib ../outside.lib")
    assert not bad3

    bad4, _ = build_v2.check_model_safe(r".include C:\Windows\System32\evil.lib")
    assert not bad4
    print("[PASS] Model safe gate (Spec §7.1) verified.")


def test_reproducible_build():
    with tempfile.TemporaryDirectory() as d1, tempfile.TemporaryDirectory() as d2:
        m1 = build_v2.build_all(Path(d1))
        m2 = build_v2.build_all(Path(d2))
        assert m1["logical_content_hash"] == m2["logical_content_hash"], "Builds must produce identical logical content hash"
        for p1, p2 in zip(m1["packs"], m2["packs"]):
            assert p1["logical_hash"] == p2["logical_hash"], f"Mismatch in {p1['file']}"
        build_v2.verify_dist(Path(d1))
    print("[PASS] Reproducible build verified (identical logical_content_hash across 2 fresh builds).")


def test_lookalikes_and_coverage():
    core_db = ROOT / "dist" / "core.sqlite"
    assert core_db.exists(), "Run scripts/db/build_v2.py first"
    con = sqlite3.connect(str(core_db))
    assert con.execute("PRAGMA user_version").fetchone()[0] == 2

    # Look-alikes MUST NOT match the wrong package by substring
    def exact_lookup(mpn: str):
        norm = "".join(ch for ch in mpn.upper() if ch.isalnum())
        return con.execute(
            "SELECT v.mpn, COALESCE(p.code,'') FROM variant v LEFT JOIN package p USING (package_id) WHERE v.mpn = ? OR v.mpn_norm = ?",
            (mpn, norm),
        ).fetchall()

    assert exact_lookup("1N4148W") == [], "1N4148W must NOT inherit 1N4148 DO-35"
    assert exact_lookup("IRFZ44NS") == [], "IRFZ44NS must NOT inherit IRFZ44NPbF TO-220AB"
    assert len(exact_lookup("IRFZ44NPbF")) == 1
    assert len(exact_lookup("1N4148-TAP")) == 1

    # Coverage-by-tier report (Spec §12)
    rows = con.execute("SELECT quantity_id, tier, variants FROM v_coverage_by_tier ORDER BY variants DESC, quantity_id").fetchall()
    assert len(rows) > 0, "Expected published coverage rows"
    print(f"[PASS] Look-alike isolation & coverage-by-tier verified ({len(rows)} quantity/tier entries):")
    for qid, tier, n in rows[:8]:
        print(f"    {qid:22s} tier={tier} variants={n}")
    con.close()


def main() -> int:
    test_schema_constraints()
    test_conflict_view_and_supersession()
    test_model_safe_gate()
    test_reproducible_build()
    test_lookalikes_and_coverage()
    print("ALL V2 DATABASE TESTS PASSED!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

