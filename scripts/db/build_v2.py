#!/usr/bin/env python3
"""
Reproducible v2 database builder for BopCore (Spec §8, §9, §11).

Reads ONLY text sources from source/ and produces:
  dist/core.sqlite                  (v2 STRICT schema, user_version=2)
  dist/models-audit-pending.sqlite  (isolated SPICE models + gate 'safe' checks)
  dist/mcu.sqlite                   (MCU specs, registers, memory map, IRQs, startup)
  dist/manifest.json                (versions, schema_version, hashes, licences,
                                     expiry, revocations, logical_content_hash)

Usage:
  python scripts/db/build_v2.py [--out dist] [--verify]
"""

import argparse
import hashlib
import json
import re
import sqlite3
import struct
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SOURCE_DIR = ROOT / "source"
SCHEMA_DIR = SOURCE_DIR / "schema"

SPEC_VERSION = "2.0.0"
SCHEMA_USER_VERSION = 2

# Gate 'safe' patterns (Spec §7.1): ngspice .control can execute shell commands;
# .include/.lib must never escape the pack via absolute paths or '..'.
CONTROL_RE = re.compile(r"^\s*\.control\b", re.IGNORECASE | re.MULTILINE)
INCLUDE_LIB_RE = re.compile(r"^\s*\.(include|lib)\s+([^\r\n]+)", re.IGNORECASE | re.MULTILINE)


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def load_json(name: str):
    return json.loads((SOURCE_DIR / name).read_text(encoding="utf-8"))


def canonical_sig(items: dict) -> str:
    if not items:
        return ""
    parts = []
    for k in sorted(items.keys()):
        v = items[k]
        if isinstance(v, (int, float)):
            parts.append(f"{k}={float(v):.15g}")
        else:
            parts.append(f"{k}={str(v).strip()}")
    return ";".join(parts)


def check_model_safe(netlist: str):
    """Spec §7.1 gate 'safe'. Returns (passed: bool, reason: str)."""
    if not netlist:
        return True, "empty netlist"
    if CONTROL_RE.search(netlist):
        return False, "forbidden .control block detected"
    for m in INCLUDE_LIB_RE.finditer(netlist):
        directive = m.group(1).lower()
        arg = m.group(2).strip().strip('"').strip("'")
        if ".." in arg:
            return False, f"forbidden parent traversal in .{directive}: {arg}"
        if arg.startswith("/") or arg.startswith("\\") or re.match(r"^[A-Za-z]:", arg):
            return False, f"forbidden absolute path in .{directive}: {arg}"
    return True, "no .control, no escaping .include/.lib"


def logical_hash_of_db(db_path: Path) -> str:
    """Deterministic hash of logical table contents (independent of SQLite page timestamps)."""
    con = sqlite3.connect(str(db_path))
    h = hashlib.sha256()
    try:
        tables = [
            r[0]
            for r in con.execute(
                "SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' ORDER BY name"
            )
        ]
        for t in tables:
            h.update(f"TABLE:{t}\n".encode("utf-8"))
            rows = con.execute(f'SELECT * FROM "{t}"').fetchall()
            # Sort canonically by stringified repr so insertion order cannot jitter hash
            encoded = []
            for row in rows:
                parts = []
                for val in row:
                    if isinstance(val, bytes):
                        parts.append(f"B:{val.hex()}")
                    elif val is None:
                        parts.append("N")
                    else:
                        parts.append(f"V:{val}")
                encoded.append("|".join(parts))
            encoded.sort()
            for line in encoded:
                h.update((line + "\n").encode("utf-8"))
    finally:
        con.close()
    return h.hexdigest()


def ensure_pack_dir(path: Path) -> None:
    if path.exists():
        path.unlink()
    path.parent.mkdir(parents=True, exist_ok=True)


def check_all_licenses_redistributable(con: sqlite3.Connection, pack_name: str) -> None:
    bad = con.execute(
        "SELECT license_id FROM license WHERE redistributable = 0"
    ).fetchall()
    if bad:
        ids = ", ".join(r[0] for r in bad)
        raise RuntimeError(f"Pack {pack_name} contains non-redistributable license(s): {ids}")


def verify_sqlite(db_path: Path) -> None:
    con = sqlite3.connect(str(db_path))
    try:
        uv = con.execute("PRAGMA user_version").fetchone()[0]
        if uv != SCHEMA_USER_VERSION:
            raise RuntimeError(f"{db_path.name}: expected user_version={SCHEMA_USER_VERSION}, got {uv}")
        ic = con.execute("PRAGMA integrity_check").fetchone()[0]
        if ic != "ok":
            raise RuntimeError(f"{db_path.name}: integrity_check failed: {ic}")
        fk = con.execute("PRAGMA foreign_key_check").fetchall()
        if fk:
            raise RuntimeError(f"{db_path.name}: foreign_key_check failed: {len(fk)} issue(s)")
    finally:
        con.close()


def build_core(out_path: Path) -> dict:
    ensure_pack_dir(out_path)
    schema = (SCHEMA_DIR / "v2_core.sql").read_text(encoding="utf-8")
    con = sqlite3.connect(str(out_path))
    con.execute("PRAGMA foreign_keys = ON")
    con.executescript(schema)

    licenses = load_json("licenses.json")
    for lic in licenses:
        con.execute(
            "INSERT INTO license (license_id, redistributable, notice) VALUES (?,?,?)",
            (lic["license_id"], lic["redistributable"], lic["notice"]),
        )
    check_all_licenses_redistributable(con, out_path.name)

    mfg_id = {}
    for name in sorted(load_json("manufacturers.json")):
        cur = con.execute("INSERT INTO manufacturer (name) VALUES (?)", (name,))
        mfg_id[name] = cur.lastrowid

    pkg_id = {}
    for code in sorted(load_json("packages.json")):
        cur = con.execute("INSERT INTO package (code) VALUES (?)", (code,))
        pkg_id[code] = cur.lastrowid

    doc_id = {}
    for doc in sorted(load_json("documents.json"), key=lambda d: d["source_key"]):
        cur = con.execute(
            "INSERT INTO document (sha256, kind, revision, url, license_id) VALUES (?,?,?,?,?)",
            (doc["sha256"], doc["kind"], doc["revision"], doc["url"], doc["license_id"]),
        )
        doc_id[doc["source_key"]] = cur.lastrowid

    quantities = load_json("quantities.json")
    for qid in sorted(quantities.keys()):
        q = quantities[qid]
        con.execute(
            "INSERT INTO quantity (quantity_id, unit, meaning) VALUES (?,?,?)",
            (qid, q["unit"], q["meaning"]),
        )

    var_id = {}
    for v in sorted(load_json("variants.json"), key=lambda x: x["variant_key"]):
        cur = con.execute(
            "INSERT INTO variant (manufacturer_id, mpn, mpn_norm, series, package_id, lifecycle) VALUES (?,?,?,?,?,?)",
            (
                mfg_id[v["manufacturer"]],
                v["mpn"],
                v["mpn_norm"],
                v["series"],
                pkg_id[v["package"]] if v["package"] else None,
                v["lifecycle"],
            ),
        )
        vid = cur.lastrowid
        var_id[v["variant_key"]] = vid
        for alias in v.get("aliases", []):
            con.execute(
                "INSERT OR IGNORE INTO variant_alias (alias_norm, variant_id, source) VALUES (?,?,?)",
                (alias, vid, "exact_export"),
            )

    for p in load_json("pins.json"):
        vid = var_id.get(p["variant_key"])
        if vid is None:
            continue
        con.execute(
            "INSERT OR IGNORE INTO pin (variant_id, number, name, electrical) VALUES (?,?,?,?)",
            (vid, p["number"], p["name"], p["electrical"]),
        )

    cond_cache = {}

    def get_condition_set(items: dict) -> int:
        sig = canonical_sig(items)
        if sig in cond_cache:
            return cond_cache[sig]
        cur = con.execute("INSERT INTO condition_set (signature) VALUES (?)", (sig,))
        csid = cur.lastrowid
        for k in sorted(items.keys()):
            val = items[k]
            if isinstance(val, (int, float)):
                con.execute(
                    "INSERT INTO condition_item (condition_set_id, key, value_num, value_text) VALUES (?,?,?,NULL)",
                    (csid, k, float(val)),
                )
            else:
                con.execute(
                    "INSERT INTO condition_item (condition_set_id, key, value_num, value_text) VALUES (?,?,NULL,?)",
                    (csid, k, str(val)),
                )
        cond_cache[sig] = csid
        return csid

    fact_count = 0
    for f in load_json("facts.json"):
        csid = get_condition_set(f.get("conditions", {}))
        did = doc_id.get(f["source_key"]) if f.get("source_key") else None
        cur = con.execute(
            """INSERT INTO fact (
                quantity_id, rating_class, status, min_value, typ_value, max_value,
                condition_set_id, pin_group_id, tier, method, document_id, page, locator, reviewed_by
            ) VALUES (?,?,?,?,?,?,?,NULL,?,?,?,?,?,?)""",
            (
                f["quantity_id"],
                f["rating_class"],
                f["status"],
                f["min_value"],
                f["typ_value"],
                f["max_value"],
                csid,
                f["tier"],
                f["method"],
                did,
                f["page"],
                f["locator"],
                f["reviewed_by"],
            ),
        )
        fid = cur.lastrowid
        for vkey in f["variant_keys"]:
            vid = var_id.get(vkey)
            if vid is not None:
                con.execute("INSERT INTO fact_applies (fact_id, variant_id) VALUES (?,?)", (fid, vid))
        fact_count += 1

    for net in load_json("thermal_networks.json"):
        vid = var_id.get(net["variant_key"])
        did = doc_id.get(net["source_key"])
        if vid is None or did is None:
            continue
        csid = get_condition_set(net.get("conditions", {}))
        cur = con.execute(
            "INSERT INTO thermal_network (variant_id, topology, to_node, condition_set_id, document_id) VALUES (?,?,?,?,?)",
            (vid, net["topology"], net["to_node"], csid, did),
        )
        nid = cur.lastrowid
        for st in net["stages"]:
            con.execute(
                "INSERT INTO thermal_stage (network_id, stage, r_k_per_w, c_j_per_k) VALUES (?,?,?,?)",
                (nid, st["stage"], st["r_k_per_w"], st["c_j_per_k"]),
            )

    for c in load_json("curves.json"):
        vid = var_id.get(c["variant_key"])
        did = doc_id.get(c["source_key"])
        if vid is None or did is None:
            continue
        csid = get_condition_set(c.get("conditions", {}))
        blob = bytearray()
        for x, y in c["points"]:
            blob.extend(struct.pack("<ff", float(x), float(y)))
        con.execute(
            """INSERT INTO curve (
                variant_id, x_quantity, y_quantity, x_scale, y_scale,
                points, y_uncertainty, condition_set_id, document_id, page
            ) VALUES (?,?,?,?,?,?,?,?,?,?)""",
            (
                vid,
                c["x_quantity"],
                c["y_quantity"],
                c["x_scale"],
                c["y_scale"],
                bytes(blob),
                c["y_uncertainty"],
                csid,
                did,
                c["page"],
            ),
        )

    for g in load_json("generic_templates.json"):
        con.execute(
            """INSERT INTO generic_template (
                template_id, display_name, category, mna_class, description, default_params_json
            ) VALUES (?,?,?,?,?,?)""",
            (
                g["template_id"],
                g["display_name"],
                g["category"],
                g["mna_class"],
                g["description"],
                g["default_params_json"],
            ),
        )

    con.commit()
    conflicts = con.execute("SELECT COUNT(*) FROM conflict").fetchone()[0]
    coverage = con.execute("SELECT quantity_id, tier, variants FROM v_coverage_by_tier").fetchall()
    con.close()
    verify_sqlite(out_path)
    return {
        "file": out_path.name,
        "sha256": sha256_file(out_path),
        "logical_hash": logical_hash_of_db(out_path),
        "license_id": "LicenseRef-BopCore-FactMetadata",
        "size_bytes": out_path.stat().st_size,
        "counts": {
            "variants": len(var_id),
            "facts": fact_count,
            "conflicts": conflicts,
        },
        "coverage_rows": len(coverage),
    }


def build_models(out_path: Path) -> dict:
    ensure_pack_dir(out_path)
    schema = (SCHEMA_DIR / "v2_models.sql").read_text(encoding="utf-8")
    con = sqlite3.connect(str(out_path))
    con.execute("PRAGMA foreign_keys = ON")
    con.executescript(schema)

    for lic in load_json("licenses.json"):
        con.execute(
            "INSERT INTO license (license_id, redistributable, notice) VALUES (?,?,?)",
            (lic["license_id"], lic["redistributable"], lic["notice"]),
        )
    check_all_licenses_redistributable(con, out_path.name)

    safe_pass = 0
    safe_fail = 0
    seen_sha = set()
    for m in load_json("models.json"):
        netlist = m.get("netlist") or ""
        sha = sha256_bytes(f"{m['library']}|{m['name']}|{netlist}".encode("utf-8"))
        if sha in seen_sha:
            continue
        seen_sha.add(sha)
        cur = con.execute(
            "INSERT INTO model (sha256, library, name, language, encrypted, pin_count, netlist, license_id) VALUES (?,?,?,?,?,?,?,?)",
            (sha, m["library"], m["name"], m["language"], m["encrypted"], m["pin_count"], netlist, m["license_id"]),
        )
        mid = cur.lastrowid
        ok, reason = check_model_safe(netlist)
        report_sha = sha256_bytes(f"safe|{sha}|{ok}|{reason}".encode("utf-8"))
        con.execute(
            "INSERT INTO model_check (model_id, gate, simulator, sim_version, result, report_sha256, detail) VALUES (?,?,?,?,?,?,?)",
            (mid, "safe", "bopcore-static", SPEC_VERSION, "pass" if ok else "fail", report_sha, reason),
        )
        if ok:
            safe_pass += 1
        else:
            safe_fail += 1

    con.commit()
    con.close()
    verify_sqlite(out_path)
    return {
        "file": out_path.name,
        "sha256": sha256_file(out_path),
        "logical_hash": logical_hash_of_db(out_path),
        "license_id": "LicenseRef-SPICE-AuditPending",
        "size_bytes": out_path.stat().st_size,
        "counts": {
            "models": safe_pass + safe_fail,
            "safe_pass": safe_pass,
            "safe_fail": safe_fail,
        },
    }


def build_mcu(out_path: Path) -> dict:
    ensure_pack_dir(out_path)
    schema = (SCHEMA_DIR / "v2_mcu.sql").read_text(encoding="utf-8")
    con = sqlite3.connect(str(out_path))
    con.execute("PRAGMA foreign_keys = ON")
    con.executescript(schema)

    for lic in load_json("licenses.json"):
        con.execute(
            "INSERT INTO license (license_id, redistributable, notice) VALUES (?,?,?)",
            (lic["license_id"], lic["redistributable"], lic["notice"]),
        )
    check_all_licenses_redistributable(con, out_path.name)

    mcu = load_json("mcu.json")
    for s in mcu["specs"]:
        con.execute(
            """INSERT INTO mcu_spec (
                mcu_id, name, aliases, vendor, family, core, arch_group, bit_width,
                clock_mhz, clock_max_mhz, flash_kb, sram_kb, vdd_min_v, vdd_max_v, vdd_nom_v,
                t_amb_min_c, t_amb_max_c, t_j_max_c, rth_ja_k_per_w, rth_jc_k_per_w, pd_max_w,
                engine_name, emulation_tier, has_fpu, has_dsp, has_mpu, svd_url, peripherals, notes, license_id
            ) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)""",
            (
                s["mcu_id"], s["name"], s.get("aliases"), s.get("vendor"), s.get("family"),
                s.get("core"), s.get("arch_group"), s.get("bit_width"),
                s.get("clock_mhz"), s.get("clock_max_mhz"), s.get("flash_kb"), s.get("sram_kb"),
                s.get("vdd_min_v"), s.get("vdd_max_v"), s.get("vdd_nom_v"),
                s.get("t_amb_min_c"), s.get("t_amb_max_c"), s.get("t_j_max_c"),
                s.get("rth_ja_c_per_w"), s.get("rth_jc_c_per_w"), s.get("pd_max_w"),
                s.get("engine_name"), s.get("emulation_tier"),
                1 if s.get("has_fpu") else 0,
                1 if s.get("has_dsp") else 0,
                1 if s.get("has_mpu") else 0,
                s.get("svd_url"), s.get("peripherals"), s.get("notes"),
                "LicenseRef-MCU-VendorDocs",
            ),
        )

    for r in mcu["registers"]:
        con.execute(
            """INSERT OR IGNORE INTO mcu_register (
                mcu_id, arch_family, reg_name, full_name, category, address_or_access,
                bit_width, reset_value, access_perm, bitfields_json, doc_reference
            ) VALUES (?,?,?,?,?,?,?,?,?,?,?)""",
            (
                r["mcu_id"], r.get("arch_family"), r["reg_name"], r.get("full_name"),
                r.get("category"), r.get("address_or_access"), r.get("bit_width"),
                r.get("reset_value"), r.get("access_perm"), r.get("bitfields_json"),
                r.get("doc_reference"),
            ),
        )

    for m in mcu["memory_map"]:
        con.execute(
            """INSERT OR IGNORE INTO mcu_memory_map (
                mcu_id, region_name, base_addr, size_bytes, access_perm, description
            ) VALUES (?,?,?,?,?,?)""",
            (
                m["mcu_id"], m["region_name"], m["base_addr"],
                m.get("size_bytes"), m.get("access_perm"), m.get("description"),
            ),
        )

    for irq in mcu["interrupts"]:
        con.execute(
            """INSERT OR IGNORE INTO mcu_interrupt (
                mcu_id, controller, vector_name, vector_addr_or_num,
                enable_reg, pending_reg, priority_reg, clear_mechanism, notes
            ) VALUES (?,?,?,?,?,?,?,?,?)""",
            (
                irq["mcu_id"], irq.get("controller"), irq["vector_name"],
                irq.get("vector_addr_or_num"), irq.get("enable_reg"), irq.get("pending_reg"),
                irq.get("priority_reg"), irq.get("clear_mechanism"), irq.get("notes"),
            ),
        )

    for st in mcu["startup_code"]:
        con.execute(
            """INSERT OR IGNORE INTO mcu_startup_code (
                mcu_id, startup_file, language, reset_vector,
                entry_symbol, linker_origin, source_repo, startup_code
            ) VALUES (?,?,?,?,?,?,?,?)""",
            (
                st["mcu_id"], st.get("startup_file"), st.get("language"),
                st.get("reset_vector"), st.get("entry_symbol"), st.get("linker_origin"),
                st.get("source_repo"), st.get("startup_code"),
            ),
        )

    for pm in mcu.get("pin_mux", []):
        con.execute(
            """INSERT OR IGNORE INTO mcu_pin_mux (
                mcu_id, pin_name, alt_function, peripheral, signal, notes
            ) VALUES (?,?,?,?,?,?)""",
            (
                pm["mcu_id"],
                pm.get("pin_name") or pm.get("pin") or "?",
                pm.get("alt_function") or pm.get("function") or "?",
                pm.get("peripheral"),
                pm.get("signal"),
                pm.get("notes"),
            ),
        )

    boards_data = load_json("boards.json")
    for b in boards_data.get("boards", []):
        con.execute(
            """INSERT OR IGNORE INTO board (
                platform, board_id, name, vendor, mcu, cpu, f_cpu,
                flash_bytes, ram_bytes, frameworks, url, license_id
            ) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)""",
            (
                b["platform"], b["board_id"], b["name"], b.get("vendor"),
                b.get("mcu"), b.get("cpu"), b.get("f_cpu"),
                b.get("flash_bytes"), b.get("ram_bytes"), b.get("frameworks"),
                b.get("url"), "LicenseRef-Board-Metadata",
            ),
        )
    for ob in boards_data.get("openplc_boards", []):
        cfg = ob.get("config_json") or "{}"
        con.execute(
            """INSERT OR IGNORE INTO openplc_board (board, platform, config_json, license_id)
               VALUES (?,?,?,?)""",
            (ob["board"], ob["platform"], cfg, "LicenseRef-Board-Metadata"),
        )

    con.commit()
    con.close()
    verify_sqlite(out_path)
    return {
        "file": out_path.name,
        "sha256": sha256_file(out_path),
        "logical_hash": logical_hash_of_db(out_path),
        "license_id": "LicenseRef-MCU-VendorDocs",
        "size_bytes": out_path.stat().st_size,
        "counts": {
            "specs": len(mcu["specs"]),
            "registers": len(mcu["registers"]),
            "memory_map": len(mcu["memory_map"]),
            "interrupts": len(mcu["interrupts"]),
            "startup_code": len(mcu["startup_code"]),
            "boards": len(boards_data.get("boards", [])),
            "openplc_boards": len(boards_data.get("openplc_boards", [])),
        },
    }


def build_all(out_dir: Path) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    packs = [
        build_core(out_dir / "core.sqlite"),
        build_models(out_dir / "models-audit-pending.sqlite"),
        build_mcu(out_dir / "mcu.sqlite"),
    ]
    combined_logical = sha256_bytes(
        "\n".join(f"{p['file']}:{p['logical_hash']}" for p in packs).encode("utf-8")
    )
    now = datetime.now(timezone.utc)
    manifest = {
        "spec": "BopCore_Component_DB_Spec_v2",
        "version": SPEC_VERSION,
        "schema_version": SCHEMA_USER_VERSION,
        "built_at": now.strftime("%Y-%m-%dT%H:%M:%SZ"),
        "expires_at": (now + timedelta(days=90)).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "logical_content_hash": combined_logical,
        "revoked_fact_ids": [],
        "revoked_model_ids": [],
        "packs": packs,
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return manifest


def verify_dist(out_dir: Path) -> None:
    manifest_path = out_dir / "manifest.json"
    if not manifest_path.exists():
        raise RuntimeError(f"Missing {manifest_path}")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest["schema_version"] != SCHEMA_USER_VERSION:
        raise RuntimeError(f"Schema version mismatch: {manifest['schema_version']}")
    for p in manifest["packs"]:
        fpath = out_dir / p["file"]
        if not fpath.exists():
            raise RuntimeError(f"Missing pack: {fpath}")
        actual_sha = sha256_file(fpath)
        if actual_sha != p["sha256"]:
            raise RuntimeError(f"Hash mismatch for {p['file']}: expected {p['sha256']}, got {actual_sha}")
        verify_sqlite(fpath)
        actual_logical = logical_hash_of_db(fpath)
        if actual_logical != p["logical_hash"]:
            raise RuntimeError(f"Logical hash mismatch for {p['file']}")
    print(f"[PASS] Verified {len(manifest['packs'])} v2 packs (logical_content_hash={manifest['logical_content_hash'][:16]}...)")


def main() -> int:
    ap = argparse.ArgumentParser(description="Build BopCore v2 SQLite packs from source/")
    ap.add_argument("--out", type=Path, default=ROOT / "dist", help="Output directory (default: dist/)")
    ap.add_argument("--verify", action="store_true", help="Verify existing dist/ manifest and packs")
    args = ap.parse_args()

    try:
        if args.verify:
            verify_dist(args.out)
            return 0
        manifest = build_all(args.out)
        print(f"Built BopCore v2 database in {args.out}:")
        for p in manifest["packs"]:
            print(f"  {p['file']}: {p['size_bytes']:,} bytes | logical={p['logical_hash'][:12]} | counts={p['counts']}")
        print(f"  logical_content_hash: {manifest['logical_content_hash']}")
        return 0
    except Exception as e:
        print(f"ERROR: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())

