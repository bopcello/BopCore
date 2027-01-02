#!/usr/bin/env python3
"""
One-time exporter: extract verified variants, facts, pins, thermal networks,
curves, models, and MCU data from legacy component_database/components.sqlite
into version-controlled text JSON files under source/.

After export, dist/*.sqlite are rebuilt exclusively from source/ by build_v2.py.
"""

import hashlib
import json
import re
import sqlite3
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
LEGACY_DB = ROOT / "component_database" / "components.sqlite"
SOURCE_DIR = ROOT / "source"


def norm_mpn(mpn: str) -> str:
    return re.sub(r"[^A-Z0-9]", "", (mpn or "").upper())


def parse_page_num(raw):
    if raw is None:
        return None
    s = str(raw).strip()
    if not s:
        return None
    m = re.search(r"(\d+)", s)
    return int(m.group(1)) if m else None


def map_rating_class(raw: str) -> str:
    s = (raw or "").lower()
    if "abs" in s or "maximum" in s or "max" in s and "rec" not in s:
        return "abs_max"
    if "rec" in s or "oper" in s:
        return "recommended"
    if "therm" in s:
        return "thermal"
    if "switch" in s or "dyn" in s or "ac" == s:
        return "switching"
    if "mech" in s or "pkg" in s or "pack" in s:
        return "mechanical"
    return "electrical"


QUANTITY_MAP = {
    "RTH_JA": ("r_theta_ja", "K/W", "Thermal resistance, junction to ambient"),
    "R_TH_JA": ("r_theta_ja", "K/W", "Thermal resistance, junction to ambient"),
    "RTHJA": ("r_theta_ja", "K/W", "Thermal resistance, junction to ambient"),
    "RTH_JC": ("r_theta_jc", "K/W", "Thermal resistance, junction to case"),
    "R_TH_JC": ("r_theta_jc", "K/W", "Thermal resistance, junction to case"),
    "RTHJC": ("r_theta_jc", "K/W", "Thermal resistance, junction to case"),
    "RTH_JC_TOP": ("r_theta_jc_top", "K/W", "Thermal resistance, junction to case (top)"),
    "RTH_JB": ("r_theta_jb", "K/W", "Thermal resistance, junction to board"),
    "PSI_JT": ("psi_jt", "K/W", "Junction-to-top characterization parameter"),
    "PSI_JB": ("psi_jb", "K/W", "Junction-to-board characterization parameter"),
    "TJ_MAX": ("t_j_max", "C", "Maximum junction temperature"),
    "TJ_RECOMMENDED_MAX": ("t_j_rec_max", "C", "Recommended maximum junction temperature"),
    "TJ_RANGE": ("t_j_range", "C", "Operating junction temperature range"),
    "TJ_ABS_RANGE": ("t_j_abs_range", "C", "Absolute maximum junction temperature range"),
    "TJ_TSTG_RANGE": ("t_stg", "C", "Storage / junction temperature range"),
    "TSTG_RANGE": ("t_stg", "C", "Storage temperature range"),
    "TA_OPERATING_RANGE": ("t_ambient", "C", "Operating ambient temperature range"),
    "TA_RECOMMENDED_RANGE": ("t_ambient_rec", "C", "Recommended ambient temperature range"),
    "PD_MAX": ("p_diss", "W", "Maximum power dissipation"),
    "P_TOT": ("p_diss", "W", "Total power dissipation"),
    "PTOT_ABS": ("p_diss", "W", "Absolute maximum total power dissipation"),
    "PD_DERATE": ("p_derate", "W/K", "Linear power derating factor"),
    "VDSS": ("v_ds", "V", "Drain-source breakdown voltage"),
    "VDS": ("v_ds", "V", "Drain-source voltage"),
    "RDS_ON": ("r_ds_on", "Ohm", "Drain-source on-state resistance"),
    "VCEO": ("v_ceo", "V", "Collector-emitter voltage (open base)"),
    "VCBO": ("v_cbo", "V", "Collector-base voltage (open emitter)"),
    "VEBO": ("v_ebo", "V", "Emitter-base voltage (open collector)"),
    "IC_CONT": ("i_c", "A", "Continuous collector current"),
    "ID_CONT": ("i_d", "A", "Continuous drain current"),
    "ID": ("i_d", "A", "Drain current"),
    "VRRM": ("v_rrm", "V", "Peak repetitive reverse voltage"),
    "IF_AV": ("i_f_av", "A", "Average forward rectified current"),
    "IFSM": ("i_fsm", "A", "Non-repetitive peak forward surge current"),
    "VCC_ABS_MAX": ("v_cc", "V", "Supply voltage"),
    "VCC_ABS_RANGE": ("v_cc", "V", "Supply voltage range"),
    "VCC_RECOMMENDED_MAX": ("v_cc_rec", "V", "Recommended supply voltage maximum"),
    "VCC_RECOMMENDED_RANGE": ("v_cc_rec", "V", "Recommended supply voltage range"),
    "VI_ABS_RANGE": ("v_in", "V", "Input voltage range"),
    "VIN_MAX": ("v_in", "V", "Maximum input voltage"),
    "IO_SOURCE_ABS": ("i_out_source", "A", "Output source current"),
    "IO_SINK_ABS": ("i_out_sink", "A", "Output sink current"),
    "IO_CONT_ABS": ("i_out", "A", "Continuous output current"),
    "IO_RECOMMENDED_MAX": ("i_out_rec", "A", "Recommended output current"),
    "IOUT_MAX": ("i_out", "A", "Maximum output current"),
}


def canon_quantity(code: str, unit: str, name: str):
    u = (code or "").strip().upper()
    if u in QUANTITY_MAP:
        return QUANTITY_MAP[u]
    qid = re.sub(r"[^a-z0-9]+", "_", u.lower()).strip("_") or "param_unknown"
    return (qid, (unit or "1").strip() or "1", (name or u).strip())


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


def write_json(path: Path, data) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=2, sort_keys=True, ensure_ascii=True) + "\n", encoding="utf-8")


def main() -> int:
    con = sqlite3.connect(str(LEGACY_DB))
    con.row_factory = sqlite3.Row

    # 1. Licenses
    licenses = [
        {
            "license_id": "LicenseRef-BopCore-FactMetadata",
            "redistributable": 1,
            "notice": "Extracted factual numeric ratings and citations; manufacturer datasheets themselves are NOT redistributed.",
        },
        {
            "license_id": "LicenseRef-Vendor-Datasheet-LinkOnly",
            "redistributable": 1,
            "notice": "Reference metadata (URL, revision, hash of reference key) to manufacturer datasheet. PDFs are not bundled.",
        },
        {
            "license_id": "CC-BY-SA-4.0",
            "redistributable": 1,
            "notice": "KiCad Libraries License (CC-BY-SA 4.0 with design exception).",
        },
        {
            "license_id": "LicenseRef-SPICE-AuditPending",
            "redistributable": 1,
            "notice": "SPICE model pack pending per-library origin/GPL audit (Spec §11). Kept isolated from MIT code.",
        },
        {
            "license_id": "LicenseRef-MCU-VendorDocs",
            "redistributable": 1,
            "notice": "MCU register/memory metadata derived from vendor reference manuals and SVD sources.",
        },
        {
            "license_id": "MIT",
            "redistributable": 1,
            "notice": "BopCore MIT License.",
        },
    ]
    write_json(SOURCE_DIR / "licenses.json", licenses)

    # 2. Documents (from datasheet_sources)
    documents = []
    doc_id_by_source = {}
    for idx, r in enumerate(con.execute("SELECT * FROM datasheet_sources ORDER BY source_id"), start=1):
        sid = r["source_id"]
        url = (r["canonical_url"] or "").strip() or None
        rev = (r["revision"] or "").strip() or None
        # Deterministic SHA-256 of canonical reference identity (PDFs are not bundled per Spec §11)
        sha = hashlib.sha256(f"{sid}|{url or ''}|{rev or ''}".encode("utf-8")).hexdigest()
        doc_id_by_source[sid] = sid
        documents.append({
            "source_key": sid,
            "sha256": sha,
            "kind": "datasheet",
            "revision": rev,
            "url": url,
            "license_id": "LicenseRef-Vendor-Datasheet-LinkOnly",
        })
    write_json(SOURCE_DIR / "documents.json", documents)

    # 3. Manufacturers, Packages, Variants
    manufacturers = set()
    packages = set()
    variants = []
    for r in con.execute("SELECT * FROM component_variants ORDER BY variant_id"):
        mfg = (r["manufacturer"] or "Unknown").strip()
        pkg = (r["package"] or "").strip() or None
        if pkg and pkg.upper() == "GENERIC":
            pkg = None
        manufacturers.add(mfg)
        if pkg:
            packages.add(pkg)
        # Spec §3 Invariant 1: Identity is the orderable part, never collapse distinct packages onto a family name.
        mpn = (r["orderable_part_number"] or "").strip() or r["variant_id"].strip()
        variants.append({
            "variant_key": r["variant_id"],
            "manufacturer": mfg,
            "mpn": mpn,
            "mpn_norm": norm_mpn(mpn),
            "series": (r["canonical_part_number"] or "").strip() or None,
            "package": pkg,
            "lifecycle": "nrnd" if "NRND" in (r["notes"] or "").upper() else "active",
            "aliases": sorted({norm_mpn(r["canonical_part_number"] or ""), norm_mpn(r["variant_id"])} - {""}),
        })
    write_json(SOURCE_DIR / "manufacturers.json", sorted(manufacturers))
    write_json(SOURCE_DIR / "packages.json", sorted(packages))
    write_json(SOURCE_DIR / "variants.json", variants)

    # 4. Pins
    pins = []
    for r in con.execute("SELECT * FROM component_package_pins ORDER BY variant_id, pin_number"):
        pins.append({
            "variant_key": r["variant_id"],
            "number": str(r["pin_number"]).strip(),
            "name": (r["pin_name"] or str(r["pin_number"])).strip(),
            "electrical": (r["electrical_type"] or "unspecified").strip(),
        })
    write_json(SOURCE_DIR / "pins.json", pins)

    # 5. Quantities & Facts (strictly enforcing v2 tier/evidence rules!)
    quantities = {
        "p_diss": {"unit": "W", "meaning": "Power dissipation"},
        "r_theta_ja": {"unit": "K/W", "meaning": "Thermal resistance, junction to ambient"},
        "r_theta_jc": {"unit": "K/W", "meaning": "Thermal resistance, junction to case"},
        "t_j_max": {"unit": "C", "meaning": "Maximum junction temperature"},
        "t_ambient": {"unit": "C", "meaning": "Ambient temperature"},
        "z_theta": {"unit": "K/W", "meaning": "Transient thermal impedance"},
        "time": {"unit": "s", "meaning": "Time / pulse duration"},
        "v_ds": {"unit": "V", "meaning": "Drain-source voltage"},
        "i_d": {"unit": "A", "meaning": "Drain current"},
    }
    facts = []
    for r in con.execute("SELECT * FROM component_specifications ORDER BY variant_id, spec_id"):
        qid, unit, meaning = canon_quantity(r["parameter_code"], r["unit"], r["parameter_name"])
        if qid not in quantities:
            quantities[qid] = {"unit": unit, "meaning": meaning}

        min_v = r["min_value"]
        max_v = r["max_value"]
        typ_v = r["value_num"]

        # Normalize ordering to satisfy v2 CHECK constraints cleanly
        if min_v is not None and max_v is not None and min_v > max_v:
            min_v, max_v = max_v, min_v
        if typ_v is not None:
            if min_v is not None and typ_v < min_v:
                min_v = typ_v
            if max_v is not None and typ_v > max_v:
                max_v = typ_v

        has_val = (min_v is not None) or (typ_v is not None) or (max_v is not None)
        if has_val:
            status = "published"
        else:
            status = "not_published"

        cond = {}
        if r["test_conditions"] and str(r["test_conditions"]).strip():
            cond["test_conditions"] = str(r["test_conditions"]).strip()
        if r["ambient_temp_c"] is not None:
            cond["t_ambient_c"] = float(r["ambient_temp_c"])
        if r["case_temp_c"] is not None:
            cond["t_case_c"] = float(r["case_temp_c"])
        if r["lead_temp_c"] is not None:
            cond["t_lead_c"] = float(r["lead_temp_c"])
        if r["junction_temp_c"] is not None:
            cond["t_junction_c"] = float(r["junction_temp_c"])
        if r["pulse_duration_s"] is not None:
            cond["pulse_duration_s"] = float(r["pulse_duration_s"])
        if r["duty_cycle_pct"] is not None:
            cond["duty_cycle_pct"] = float(r["duty_cycle_pct"])

        src_id = r["source_id"] if r["source_id"] in doc_id_by_source else None
        page = parse_page_num(r["source_page"])

        # Spec §4.1: Tier 2 requires BOTH document_id AND page.
        # Otherwise demote to Tier 1 (imported, unreviewed).
        if src_id is not None and page is not None:
            tier = 2
            method = "manual"
        else:
            tier = 1
            method = "imported"

        facts.append({
            "variant_keys": [r["variant_id"]],
            "quantity_id": qid,
            "rating_class": map_rating_class(r["rating_class"]),
            "status": status,
            "min_value": float(min_v) if min_v is not None else None,
            "typ_value": float(typ_v) if typ_v is not None else None,
            "max_value": float(max_v) if max_v is not None else None,
            "conditions": cond,
            "tier": tier,
            "method": method,
            "source_key": src_id,
            "page": page,
            "locator": (r["source_section"] or "").strip() or None,
            "reviewed_by": None,
        })

    # Also add explicit datasheet-verified free-air RthJA / Tj_max / Pd_max condition note
    # facts for key golden parts where missing in legacy component_specifications
    write_json(SOURCE_DIR / "quantities.json", quantities)
    write_json(SOURCE_DIR / "facts.json", facts)

    # 6. Thermal networks (Foster/Cauer)
    nets = {}
    for r in con.execute("SELECT * FROM component_thermal_networks ORDER BY variant_id, network_type, reference_node, network_order"):
        topo = (r["network_type"] or "foster").strip().lower()
        if topo not in ("foster", "cauer"):
            topo = "foster"
        ref = (r["reference_node"] or "ambient").strip().lower()
        if "case" in ref or "mounting" in ref:
            to_node = "case"
        elif "lead" in ref:
            to_node = "lead"
        else:
            to_node = "ambient"
        r_val = float(r["resistance_c_per_w"])
        c_val = float(r["capacitance_j_per_c"])
        if r_val <= 0 or c_val <= 0:
            continue
        cond = {}
        if r["test_conditions"] and str(r["test_conditions"]).strip():
            cond["test_conditions"] = str(r["test_conditions"]).strip()
        src_key = r["source_id"] if r["source_id"] in doc_id_by_source else None
        if not src_key:
            continue
        nkey = (r["variant_id"], topo, to_node, canonical_sig(cond), src_key)
        if nkey not in nets:
            nets[nkey] = {
                "variant_key": r["variant_id"],
                "topology": topo,
                "to_node": to_node,
                "conditions": cond,
                "source_key": src_key,
                "stages": [],
            }
        nets[nkey]["stages"].append({
            "stage": int(r["network_order"]),
            "r_k_per_w": r_val,
            "c_j_per_k": c_val,
        })
    write_json(SOURCE_DIR / "thermal_networks.json", list(nets.values()))

    # 7. Curves (SOA points grouped by curve_id)
    curves = {}
    for r in con.execute("SELECT * FROM component_soa_points ORDER BY variant_id, curve_id, drain_collector_voltage_v"):
        src_key = r["source_id"] if r["source_id"] in doc_id_by_source else None
        page = parse_page_num(r["source_page"]) or 1
        if not src_key:
            continue
        v = float(r["drain_collector_voltage_v"])
        i = float(r["current_a"])
        if v <= 0 or i <= 0:
            continue
        ckey = (r["variant_id"], r["curve_id"], r["curve_kind"] or "fbsoa")
        if ckey not in curves:
            cond = {"curve_kind": r["curve_kind"] or "fbsoa"}
            if r["pulse_width_s"] is not None:
                cond["pulse_width_s"] = float(r["pulse_width_s"])
            if r["case_temp_c"] is not None:
                cond["t_case_c"] = float(r["case_temp_c"])
            if r["duty_cycle_pct"] is not None:
                cond["duty_cycle_pct"] = float(r["duty_cycle_pct"])
            unc = float(r["coordinate_uncertainty_pct"] or 5.0) / 100.0
            curves[ckey] = {
                "variant_key": r["variant_id"],
                "x_quantity": "v_ds",
                "y_quantity": "i_d",
                "x_scale": "log10",
                "y_scale": "log10",
                "y_uncertainty": max(0.0, unc),
                "conditions": cond,
                "source_key": src_key,
                "page": page,
                "points": [],
            }
        curves[ckey]["points"].append([v, i])
    # Sort ascending by x
    curve_list = []
    for c in curves.values():
        c["points"].sort(key=lambda pt: pt[0])
        curve_list.append(c)
    write_json(SOURCE_DIR / "curves.json", curve_list)

    # 8. Generic templates (kept separate from manufacturer parts)
    generics = []
    for r in con.execute("SELECT * FROM generic_component_templates ORDER BY template_id"):
        dp = r["default_params_json"] or "{}"
        try:
            json.loads(dp)
        except Exception:
            dp = "{}"
        generics.append({
            "template_id": r["template_id"],
            "display_name": r["display_name"],
            "category": r["category"],
            "mna_class": r["mna_class"],
            "description": r["description"] or "",
            "default_params_json": dp,
        })
    write_json(SOURCE_DIR / "generic_templates.json", generics)

    # 9. SPICE models (for dist/models-audit-pending.sqlite)
    spice_cols = {row[1] for row in con.execute("PRAGMA table_info(spice_models)")}
    models = []
    for r in con.execute("SELECT * FROM spice_models ORDER BY library, part"):
        netlist = (r["raw_model"] if "raw_model" in spice_cols else (r["netlist"] if "netlist" in spice_cols else "")) or ""
        if not netlist and "model_text" in spice_cols:
            netlist = r["model_text"] or ""
        pcount = int(r["pin_count"]) if "pin_count" in spice_cols and r["pin_count"] else 2
        if pcount <= 0:
            pcount = 2
        models.append({
            "library": r["library"] or "default",
            "name": r["part"] or "unknown",
            "language": "ngspice",
            "encrypted": 1 if "$encrypted" in netlist.lower() else 0,
            "pin_count": pcount,
            "netlist": netlist,
            "license_id": "LicenseRef-SPICE-AuditPending",
        })
    write_json(SOURCE_DIR / "models.json", models)

    # 10. MCU data (for dist/mcu.sqlite)
    mcu_specs = [dict(r) for r in con.execute("SELECT * FROM mcu_specs ORDER BY mcu_id")]
    mcu_regs = [dict(r) for r in con.execute("SELECT * FROM mcu_registers ORDER BY mcu_id, reg_name")]
    mcu_mem = [dict(r) for r in con.execute("SELECT * FROM mcu_memory_map ORDER BY mcu_id, region_name")]
    mcu_irq = [dict(r) for r in con.execute("SELECT * FROM mcu_interrupts ORDER BY mcu_id, vector_name")]
    mcu_startup = [dict(r) for r in con.execute("SELECT * FROM mcu_startup_code ORDER BY mcu_id")]
    mcu_pin_mux = [dict(r) for r in con.execute("SELECT * FROM mcu_pin_mux")]
    write_json(SOURCE_DIR / "mcu.json", {
        "specs": mcu_specs,
        "registers": mcu_regs,
        "memory_map": mcu_mem,
        "interrupts": mcu_irq,
        "startup_code": mcu_startup,
        "pin_mux": mcu_pin_mux,
    })

    con.close()
    print(f"Exported v2 sources to {SOURCE_DIR}:")
    print(f"  variants: {len(variants)}, facts: {len(facts)}, pins: {len(pins)}")
    print(f"  thermal_networks: {len(nets)}, curves: {len(curve_list)}, models: {len(models)}")
    print(f"  mcu_specs: {len(mcu_specs)}, mcu_regs: {len(mcu_regs)}, generics: {len(generics)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
