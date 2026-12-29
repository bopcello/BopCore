#!/usr/bin/env python3
"""
Enrich component_database/components.sqlite with:
1. component_thermal_specs: Thermal resistance (RthJA, RthJC), Tj_max, Tamb_min/max,
   Pd_max, V_max, I_max, thermal capacitance, and provenance for every component
   across spice_models, kicad_symbols, stm32_limits, boards, femm_materials,
   power_std_types, openplc_boards, and xilinx7_fabric.
2. component_spice_normalized: Ready-to-run ngspice .MODEL / .SUBCKT netlists and
   normalized MNA parameters for all 4,243 spice_models.
"""

import json
import re
import sqlite3
from pathlib import Path

DB_PATH = Path(__file__).resolve().parent.parent / "component_database" / "components.sqlite"

# Datasheet-verified thermal & electrical specs for flagship/common parts
# Format: (pattern_upper, package, rth_ja, rth_jc, tj_max, tamb_min, tamb_max, pd_max, v_max, i_max, c_th, datasheet_note)
DATASHEET_VERIFIED = {
    "1N4148":      ("DO-35",     350.0, 120.0, 175.0, -65.0, 175.0,  0.50,  100.0,  0.30, 0.25, "Vishay/OnSemi 1N4148 DO-35"),
    "1N4007":      ("DO-41",      55.0,  15.0, 150.0, -55.0, 150.0,  3.00, 1000.0,  1.00, 0.80, "Vishay 1N4007 DO-41"),
    "1N5819":      ("DO-41",      80.0,  20.0, 150.0, -65.0, 150.0,  1.50,   40.0,  1.00, 0.80, "Vishay/ST 1N5819 Schottky DO-41"),
    "BZX84C5V1":   ("SOT-23",    420.0, 150.0, 150.0, -65.0, 150.0,  0.30,    5.1,  0.25, 0.10, "Nexperia/Vishay BZX84C5V1 SOT-23"),
    "2N2222":      ("TO-92",     200.0,  83.3, 150.0, -55.0, 150.0,  0.625,  40.0,  0.80, 0.35, "OnSemi PN2222A/2N2222 TO-92"),
    "2N2222A":     ("TO-18",     200.0,  60.0, 175.0, -65.0, 175.0,  0.50,   40.0,  0.80, 0.40, "OnSemi 2N2222A TO-18"),
    "2N3904":      ("TO-92",     200.0,  83.3, 150.0, -55.0, 150.0,  0.625,  40.0,  0.20, 0.35, "OnSemi 2N3904 TO-92"),
    "2N3906":      ("TO-92",     200.0,  83.3, 150.0, -55.0, 150.0,  0.625,  40.0,  0.20, 0.35, "OnSemi 2N3906 TO-92"),
    "BC547":       ("TO-92",     250.0,  83.3, 150.0, -65.0, 150.0,  0.50,   45.0,  0.10, 0.35, "OnSemi BC547 TO-92"),
    "BC557":       ("TO-92",     250.0,  83.3, 150.0, -65.0, 150.0,  0.50,   45.0,  0.10, 0.35, "OnSemi BC557 TO-92"),
    "TIP120":      ("TO-220",     62.5,   1.92,150.0, -65.0, 150.0, 65.0,   60.0,  5.00, 2.50, "OnSemi TIP120 Darlington TO-220"),
    "2N3055":      ("TO-3",       35.0,   1.52,200.0, -65.0, 200.0,115.0,   60.0, 15.00, 8.00, "OnSemi 2N3055 TO-3"),
    "IRF540N":     ("TO-220AB",   62.0,   1.15,175.0, -55.0, 175.0,130.0,  100.0, 33.00, 2.50, "Infineon IRF540N TO-220AB"),
    "IRFZ44N":     ("TO-220AB",   62.0,   1.50,175.0, -55.0, 175.0, 94.0,   55.0, 49.00, 2.50, "Infineon IRFZ44N TO-220AB"),
    "IRLZ44N":     ("TO-220AB",   62.0,   1.40,175.0, -55.0, 175.0,110.0,   55.0, 47.00, 2.50, "Infineon IRLZ44N TO-220AB"),
    "2N7000":      ("TO-92",     312.5, 125.0, 150.0, -55.0, 150.0,  0.40,   60.0,  0.20, 0.30, "OnSemi 2N7000 TO-92"),
    "BS170":       ("TO-92",     150.0,  60.0, 150.0, -55.0, 150.0,  0.83,   60.0,  0.50, 0.35, "OnSemi BS170 TO-92"),
    "2N5457":      ("TO-92",     357.0, 125.0, 150.0, -55.0, 150.0,  0.35,   25.0,  0.01, 0.30, "OnSemi 2N5457 JFET TO-92"),
    "LM7805":      ("TO-220",     65.0,   5.0, 150.0,   0.0, 125.0, 15.0,   35.0,  1.50, 2.50, "TI/ST LM7805 TO-220"),
    "LM317":       ("TO-220",     50.0,   5.0, 150.0,   0.0, 125.0, 15.0,   40.0,  1.50, 2.50, "TI LM317 TO-220"),
    "AMS1117-3.3": ("SOT-223",    90.0,  15.0, 150.0, -40.0, 125.0,  1.20,   15.0,  1.00, 0.60, "AMS1117-3.3 SOT-223"),
    "LM358":       ("SOIC-8",    150.0,  40.0, 150.0,   0.0,  70.0,  0.625,  32.0,  0.04, 0.40, "TI/OnSemi LM358 SOIC-8"),
    "TL072":       ("SOIC-8",    115.0,  35.0, 150.0, -40.0,  85.0,  0.68,   36.0,  0.04, 0.40, "TI TL072 SOIC-8"),
    "NE555":       ("DIP-8",     105.0,  35.0, 150.0,   0.0,  70.0,  0.60,   16.0,  0.20, 0.60, "TI NE555 DIP-8"),
    "TLC555":      ("SOIC-8",    135.0,  40.0, 150.0, -40.0,  85.0,  0.60,   15.0,  0.10, 0.40, "TI TLC555 SOIC-8"),
    "74HC00":      ("SOIC-14",    96.0,  35.0, 150.0, -40.0, 125.0,  0.50,    6.0,  0.05, 0.50, "Nexperia/TI 74HC00 SOIC-14"),
    "MOC3021":     ("DIP-6",     227.0,  80.0, 100.0, -40.0,  85.0,  0.33,  400.0,  0.10, 0.50, "OnSemi MOC3021 DIP-6"),
    "BT136":       ("TO-220AB",   60.0,   3.0, 125.0, -40.0, 125.0,  5.00,  600.0,  4.00, 2.50, "NXP/WeEn BT136 TO-220AB"),
    "BTA16":       ("TO-220AB",   60.0,   2.1, 125.0, -40.0, 125.0, 12.00,  600.0, 16.00, 2.50, "STMicro BTA16 TO-220AB"),
    "ATMEGA328P":  ("TQFP-32",    60.0,  20.0, 150.0, -40.0,  85.0,  0.50,    5.5,  0.20, 0.70, "Microchip ATmega328P TQFP-32"),
    "ESP32-WROOM": ("SMD-MOD",    45.0,  15.0, 125.0, -40.0,  85.0,  2.50,    3.6,  0.50, 2.00, "Espressif ESP32-WROOM-32"),
}

# JEDEC JESD51 standard package thermal lookup: (rth_ja, rth_jc, tj_max, pd_max, c_th)
JEDEC_PACKAGES = [
    ("TO-247",   38.0,  1.0, 175.0, 150.0, 4.0),
    ("TO-220",   62.0,  2.0, 150.0,  65.0, 2.5),
    ("TO-3",     35.0,  1.5, 200.0, 115.0, 8.0),
    ("D2PAK",    45.0,  1.5, 175.0,  80.0, 2.0),
    ("TO-263",   45.0,  1.5, 175.0,  80.0, 2.0),
    ("DPAK",     70.0,  2.5, 175.0,  35.0, 1.2),
    ("TO-252",   70.0,  2.5, 175.0,  35.0, 1.2),
    ("SOT-223",  75.0, 15.0, 150.0,   1.5, 0.6),
    ("TO-92",   200.0, 80.0, 150.0,   0.625,0.35),
    ("SOT-23",  250.0,100.0, 150.0,   0.35, 0.12),
    ("SOD-123", 300.0,110.0, 150.0,   0.40, 0.15),
    ("DO-35",   320.0,120.0, 175.0,   0.50, 0.25),
    ("DO-41",    75.0, 20.0, 150.0,   1.50, 0.80),
    ("DO-214AC",110.0, 25.0, 150.0,   1.50, 0.50),
    ("SMA",     110.0, 25.0, 150.0,   1.50, 0.50),
    ("DO-214AA", 75.0, 20.0, 150.0,   3.00, 0.70),
    ("SMB",      75.0, 20.0, 150.0,   3.00, 0.70),
    ("SMC",      55.0, 15.0, 150.0,   5.00, 1.00),
    ("QFN",      35.0,  8.0, 150.0,   2.50, 0.80),
    ("DFN",      45.0, 12.0, 150.0,   1.50, 0.50),
    ("LQFP",     52.0, 15.0, 150.0,   1.20, 0.90),
    ("TQFP",     58.0, 18.0, 150.0,   1.00, 0.75),
    ("TSSOP",   125.0, 40.0, 150.0,   0.50, 0.35),
    ("MSOP",    140.0, 45.0, 150.0,   0.45, 0.30),
    ("SOIC-16",  90.0, 30.0, 150.0,   0.75, 0.55),
    ("SOIC-14",  95.0, 35.0, 150.0,   0.70, 0.50),
    ("SOIC-8",  115.0, 38.0, 150.0,   0.65, 0.40),
    ("SOIC",    105.0, 35.0, 150.0,   0.70, 0.45),
    ("DIP-16",   80.0, 28.0, 150.0,   0.90, 0.75),
    ("DIP-14",   85.0, 30.0, 150.0,   0.85, 0.70),
    ("DIP-8",   100.0, 35.0, 150.0,   0.70, 0.60),
    ("DIP",      85.0, 30.0, 150.0,   0.80, 0.65),
    ("BGA",      32.0,  8.0, 125.0,   3.00, 1.20),
    ("WLCSP",    65.0, 15.0, 125.0,   0.80, 0.25),
    ("0402",    500.0,200.0, 155.0,   0.063,0.03),
    ("0603",    380.0,150.0, 155.0,   0.10, 0.05),
    ("0805",    300.0,120.0, 155.0,   0.125,0.08),
    ("1206",    200.0, 80.0, 155.0,   0.25, 0.15),
    ("2512",     85.0, 30.0, 155.0,   1.00, 0.40),
]

def match_jedec(text):
    u = (text or "").upper()
    for pkg, rja, rjc, tj, pd, cth in JEDEC_PACKAGES:
        if pkg in u:
            return pkg, rja, rjc, tj, pd, cth
    return "GENERIC", 120.0, 40.0, 150.0, 0.50, 0.50

def parse_qucs_quoted(model_text):
    return re.findall(r'"([^"]*)"', model_text or "")

def clean_spice_val(v, default="0"):
    if not v:
        return default
    v = v.strip().replace(" ", "")
    for unit in ("Ohm", "ohm", "nH", "uH", "mH", "pF", "nF", "uF"):
        if v.endswith(unit):
            # Keep SPICE prefix if nH->n, uH->u, etc.
            if unit in ("Ohm", "ohm"):
                v = v[:-3]
            else:
                v = v[:-1]
    return v or default

def sanitize_ident(s):
    s = re.sub(r'[^A-Za-z0-9_]', '_', s or 'PART')
    if s and s[0].isdigit():
        s = 'M_' + s
    return s

def normalize_spice_model(library, part, model_type, model_text):
    txt = (model_text or "").strip()
    mname = sanitize_ident(f"{library}_{part}")
    mna_params = {}
    pin_names = ["1", "2"]
    mna_class = "subckt"
    spice_type = "SUBCKT"
    ng_netlist = ""

    if txt.startswith("<Diode "):
        q = parse_qucs_quoted(txt)
        is_val = q[0] if len(q) > 0 else "1e-14"
        n_val = q[1] if len(q) > 1 else "1.0"
        cjo_val = q[2] if len(q) > 2 else "4p"
        m_val = q[3] if len(q) > 3 else "0.5"
        vj_val = q[4] if len(q) > 4 else "0.7"
        rs_val = q[9] if len(q) > 9 else "0.5"
        tt_val = q[10] if len(q) > 10 else "1n"
        bv_val = q[15] if len(q) > 15 else "100"
        ibv_val = q[16] if len(q) > 16 else "1u"
        spice_type = "D"
        mna_class = "zener" if "Z-Diode" in library else ("schottky" if "Schottky" in library else "diode")
        pin_names = ["A", "K"]
        ng_netlist = f".MODEL {mname} D(IS={is_val} N={n_val} RS={rs_val} CJO={cjo_val} VJ={vj_val} M={m_val} TT={tt_val} BV={bv_val} IBV={ibv_val})"
        mna_params = {"Is": is_val, "N": n_val, "Rs": rs_val, "Bv": bv_val, "Vf": "0.35" if mna_class == "schottky" else "0.7"}

    elif txt.startswith("<_BJT "):
        q = parse_qucs_quoted(txt)
        pol = (q[0].upper() if len(q) > 0 else "NPN")
        if pol not in ("NPN", "PNP"):
            pol = "NPN"
        is_val = q[1] if len(q) > 1 else "1e-14"
        nf_val = q[2] if len(q) > 2 else "1"
        vaf_val = q[6] if len(q) > 6 else "100"
        bf_val = q[12] if len(q) > 12 else "150"
        br_val = q[13] if len(q) > 13 else "2"
        rc_val = q[16] if len(q) > 16 else "1"
        re_val = q[17] if len(q) > 17 else "0.5"
        rb_val = q[18] if len(q) > 18 else "10"
        spice_type = pol
        mna_class = "bjt_pnp" if pol == "PNP" else "bjt_npn"
        pin_names = ["C", "B", "E"]
        ng_netlist = f".MODEL {mname} {pol}(IS={is_val} BF={bf_val} NF={nf_val} VAF={vaf_val} BR={br_val} RB={rb_val} RC={rc_val} RE={re_val})"
        mna_params = {"pol": pol, "Bf": bf_val, "Vaf": vaf_val, "Is": is_val}

    elif txt.startswith("<VDMOS ") or txt.startswith("<_MOSFET "):
        q = parse_qucs_quoted(txt)
        pol_raw = (q[0].lower() if len(q) > 0 else "n")
        pol = "PMOS" if ("p" in pol_raw) else "NMOS"
        vto_val = q[2] if len(q) > 2 else ("-2.0" if pol == "PMOS" else "2.0")
        kp_val = q[3] if len(q) > 3 else "1.0"
        lam_val = q[5] if len(q) > 5 else "0.01"
        rd_val = q[6] if len(q) > 6 else "0.05"
        rs_val = q[7] if len(q) > 7 else "0.05"
        spice_type = pol
        mna_class = "mosfet_p" if pol == "PMOS" else "mosfet_n"
        pin_names = ["D", "G", "S"]
        ng_netlist = f".MODEL {mname} {pol}(LEVEL=1 VTO={vto_val} KP={kp_val} LAMBDA={lam_val} RD={rd_val} RS={rs_val})"
        mna_params = {"pol": pol, "Vto": vto_val, "Kp": kp_val, "Rd": rd_val}

    elif txt.startswith("<JFET "):
        q = parse_qucs_quoted(txt)
        pol_raw = (q[0].lower() if len(q) > 0 else "n")
        pol = "PJF" if ("p" in pol_raw) else "NJF"
        vto_val = q[1] if len(q) > 1 else "-2.0"
        beta_val = q[2] if len(q) > 2 else "1m"
        lam_val = q[3] if len(q) > 3 else "0.01"
        spice_type = pol
        mna_class = "jfet_p" if pol == "PJF" else "jfet_n"
        pin_names = ["D", "G", "S"]
        ng_netlist = f".MODEL {mname} {pol}(VTO={vto_val} BETA={beta_val} LAMBDA={lam_val})"
        mna_params = {"pol": pol, "Vto": vto_val, "Beta": beta_val}

    elif txt.startswith("<CORE "):
        q = parse_qucs_quoted(txt)
        ms = q[0] if len(q) > 0 else "400k"
        a = q[1] if len(q) > 1 else "100"
        k = q[2] if len(q) > 2 else "50"
        alpha = q[3] if len(q) > 3 else "1m"
        c = q[4] if len(q) > 4 else "0.1"
        spice_type = "CORE"
        mna_class = "ferrite_core"
        pin_names = ["1", "2"]
        ng_netlist = f"* Ferrite Core {part}: Ms={ms} A={a} K={k} Alpha={alpha} C={c}\n.MODEL {mname} L(IND=1m)"
        mna_params = {"Ms": ms, "A": a, "K": k, "Alpha": alpha, "C": c}

    elif ".MODEL " in txt.upper() or ".SUBCKT " in txt.upper():
        spice_type = "SUBCKT" if ".SUBCKT " in txt.upper() else "MODEL"
        mna_class = "spice_native"
        ng_netlist = txt

    elif txt.startswith(".Def:"):
        # Parse Qucs .Def: subcircuit header pins
        first_line = txt.splitlines()[0]
        tokens = first_line.split()
        pins = [t for t in tokens[1:] if "=" not in t]
        if not pins:
            pins = ["1", "2"]
        pin_names = [f"P{i+1}" for i in range(len(pins))]
        lib_l = library.lower()
        if "opamp" in lib_l or "comparator" in lib_l:
            mna_class = "opamp" if "opamp" in lib_l else "comparator"
        elif "regulator" in lib_l:
            mna_class = "regulator"
        elif "555" in lib_l:
            mna_class = "timer555"
        elif "varistor" in lib_l:
            mna_class = "varistor"
        elif "bridge" in lib_l:
            mna_class = "diode_bridge"
        elif "digital" in lib_l:
            mna_class = "digital_ic"
        elif "tube" in lib_l:
            mna_class = "vacuum_tube"
        elif "pmos" in lib_l:
            mna_class = "mosfet_p"
        elif "nmos" in lib_l or "vdmos" in lib_l:
            mna_class = "mosfet_n"
        elif "z-diode" in lib_l:
            mna_class = "zener"
        elif "diode" in lib_l:
            mna_class = "diode"
        else:
            mna_class = "subckt"

        # Translate basic Qucs .Def lines to SPICE .SUBCKT
        spice_lines = [f".SUBCKT {mname} " + " ".join(pins)]
        model_defs = []
        for line in txt.splitlines()[1:]:
            s = line.strip()
            if not s or s.startswith(".Def:End"):
                continue
            if s.startswith("R:"):
                parts = s.split()
                if len(parts) >= 4:
                    rname = parts[0].replace(":", "_")
                    rval = "1k"
                    for p in parts[3:]:
                        if p.startswith('R="'):
                            rval = clean_spice_val(p[3:].rstrip('"'), "1k")
                    spice_lines.append(f"{rname} {parts[1]} {parts[2]} {rval}")
            elif s.startswith("C:"):
                parts = s.split()
                if len(parts) >= 4:
                    cname = parts[0].replace(":", "_")
                    cval = "1u"
                    for p in parts[3:]:
                        if p.startswith('C="'):
                            cval = clean_spice_val(p[3:].rstrip('"'), "1u")
                    spice_lines.append(f"{cname} {parts[1]} {parts[2]} {cval}")
            elif s.startswith("L:"):
                parts = s.split()
                if len(parts) >= 4:
                    lname = parts[0].replace(":", "_")
                    lval = "1u"
                    for p in parts[3:]:
                        if p.startswith('L="'):
                            lval = clean_spice_val(p[3:].rstrip('"'), "1u")
                    spice_lines.append(f"{lname} {parts[1]} {parts[2]} {lval}")
            elif s.startswith("Diode:"):
                parts = s.split()
                if len(parts) >= 3:
                    dname = parts[0].replace(":", "_")
                    dm = f"{mname}_{dname}"
                    spice_lines.append(f"{dname} {parts[1]} {parts[2]} {dm}")
                    model_defs.append(f".MODEL {dm} D(IS=1e-14 N=1.2)")
        spice_lines.extend(model_defs)
        spice_lines.append(f".ENDS {mname}")
        ng_netlist = "\n".join(spice_lines)

    else:
        ng_netlist = f"* Raw {library}/{part}\n.MODEL {mname} R(R=100)"

    return (
        library, part, library, len(pin_names), json.dumps(pin_names),
        spice_type, mname, ng_netlist, mna_class, json.dumps(mna_params)
    )

def safe_float(v, default=0.0):
    if v is None or v == "":
        return default
    try:
        return float(v)
    except (ValueError, TypeError):
        return default

def main():
    conn = sqlite3.connect(str(DB_PATH))
    cur = conn.cursor()

    cur.execute("DROP TABLE IF EXISTS component_thermal_specs")
    cur.execute("""
        CREATE TABLE component_thermal_specs (
            part_key TEXT PRIMARY KEY,
            source_table TEXT,
            library TEXT,
            part_name TEXT,
            package TEXT,
            rth_ja_c_per_w REAL,
            rth_jc_c_per_w REAL,
            tj_max_c REAL,
            t_amb_min_c REAL,
            t_amb_max_c REAL,
            pd_max_w REAL,
            v_max_v REAL,
            i_max_a REAL,
            thermal_cap_j_per_c REAL,
            data_source TEXT,
            datasheet_url TEXT
        )
    """)

    cur.execute("DROP TABLE IF EXISTS component_spice_normalized")
    cur.execute("""
        CREATE TABLE component_spice_normalized (
            library TEXT,
            part TEXT,
            category TEXT,
            pin_count INTEGER,
            pin_names_json TEXT,
            spice_type TEXT,
            spice_model_name TEXT,
            ngspice_netlist TEXT,
            mna_class TEXT,
            mna_params_json TEXT,
            PRIMARY KEY (library, part)
        )
    """)

    thermal_rows = []
    seen_keys = set()

    def add_thermal(row):
        if row[0] not in seen_keys:
            seen_keys.add(row[0])
            thermal_rows.append(row)

    # 1. Datasheet-verified flagship entries
    for part, spec in DATASHEET_VERIFIED.items():
        pkg, rja, rjc, tj, tmin, tmax, pd, vmax, imax, cth, src = spec
        add_thermal((f"DS:{part}", "datasheet", "Flagship", part, pkg, rja, rjc, tj, tmin, tmax, pd, vmax, imax, cth, f"datasheet_verified:{src}", ""))

    # 2. STM32 limits (2,282 rows)
    for part, family, pkg, core, max_mhz, ram_kb, flash_kb, io_cnt, vmin, vmax, tmin, tmax, ilow, irun in cur.execute(
        "SELECT part, family, package, core, max_mhz, ram_kb, flash_kb, io_count, vdd_min_v, vdd_max_v, temp_min_c, temp_max_c, current_lowest_uA, current_run_uA_per_MHz FROM stm32_limits"
    ).fetchall():
        jpkg, rja, rjc, tj, pd, cth = match_jedec(pkg)
        tmax_f = safe_float(tmax, 85.0)
        tmin_f = safe_float(tmin, -40.0)
        vmax_f = safe_float(vmax, 3.6)
        add_thermal((f"STM32:{part}", "stm32_limits", family or "STM32", part, pkg or jpkg, rja, rjc, max(125.0, tmax_f + 20.0), tmin_f, tmax_f, pd, vmax_f, 0.25, cth, "stm32_limits+jedec", ""))

    # 3. Spice models (4,243 rows) + normalize SPICE
    spice_norm_rows = []
    for lib, part, desc, mtype, mtext in cur.execute("SELECT library, part, description, model_type, model_text FROM spice_models").fetchall():
        norm = normalize_spice_model(lib, part, mtype, mtext)
        spice_norm_rows.append(norm)

        u = part.upper()
        matched_ds = None
        for k, v in DATASHEET_VERIFIED.items():
            if k in u:
                matched_ds = v
                break
        if matched_ds:
            pkg, rja, rjc, tj, tmin, tmax, pd, vmax, imax, cth, src = matched_ds
            add_thermal((f"SPICE:{lib}:{part}", "spice_models", lib, part, pkg, rja, rjc, tj, tmin, tmax, pd, vmax, imax, cth, f"datasheet_verified:{src}", ""))
        else:
            lib_l = (lib or "").lower()
            if "vdmos" in lib_l or "mosfet" in lib_l:
                pkg, rja, rjc, tj, pd, vmax, imax, cth = "TO-220/DPAK", 62.0, 2.0, 175.0, 45.0, 100.0, 20.0, 2.0
            elif "bjt" in lib_l or "transistor" in lib_l:
                pkg, rja, rjc, tj, pd, vmax, imax, cth = "TO-92/SOT-23", 200.0, 75.0, 150.0, 0.625, 60.0, 0.8, 0.35
            elif "z-diode" in lib_l or "diode" in lib_l or "bridge" in lib_l:
                pkg, rja, rjc, tj, pd, vmax, imax, cth = "DO-41/SMA", 90.0, 25.0, 150.0, 1.5, 200.0, 1.0, 0.5
            elif "varistor" in lib_l:
                pkg, rja, rjc, tj, pd, vmax, imax, cth = "DISC", 45.0, 10.0, 125.0, 1.0, 400.0, 100.0, 1.5
            elif "opamp" in lib_l or "comparator" in lib_l or "555" in lib_l or "analog" in lib_l:
                pkg, rja, rjc, tj, pd, vmax, imax, cth = "SOIC-8", 115.0, 38.0, 150.0, 0.65, 36.0, 0.05, 0.4
            elif "regulator" in lib_l:
                pkg, rja, rjc, tj, pd, vmax, imax, cth = "TO-220", 65.0, 5.0, 150.0, 15.0, 35.0, 1.5, 2.5
            else:
                pkg, rja, rjc, tj, pd, vmax, imax, cth = "GENERIC", 120.0, 40.0, 150.0, 0.5, 30.0, 0.2, 0.5
            add_thermal((f"SPICE:{lib}:{part}", "spice_models", lib, part, pkg, rja, rjc, tj, -40.0, 125.0, pd, vmax, imax, cth, "spice_class+jedec", ""))

    # 4. KiCad symbols (20,724 rows)
    for lib, sym, fp, ds_url in cur.execute("SELECT library, symbol, footprint, datasheet_url FROM kicad_symbols").fetchall():
        jpkg, rja, rjc, tj, pd, cth = match_jedec(fp)
        add_thermal((f"KICAD:{lib}:{sym}", "kicad_symbols", lib, sym, fp or jpkg, rja, rjc, tj, -40.0, 85.0, pd, 30.0, 1.0, cth, "kicad_footprint+jedec", ds_url or ""))

    # 5. FEMM materials (410 rows)
    for lib_file, mat, props_json in cur.execute("SELECT library_file, material, properties_json FROM femm_materials").fetchall():
        props = json.loads(props_json or "{}")
        kx = float(props.get("kx", 1.0) or 1.0)
        qv = float(props.get("qv", 1.0) or 1.0)
        rja_eq = max(0.5, min(500.0, 10.0 / max(0.01, kx)))
        add_thermal((f"FEMM:{lib_file}:{mat}", "femm_materials", lib_file, mat, "MATERIAL", rja_eq, rja_eq * 0.2, 200.0, -50.0, 180.0, 100.0, 1000.0, 100.0, qv, "femm_heatlib", ""))

    # 6. Power std types (67 rows)
    for elem, tname, pjson in cur.execute("SELECT element, type_name, parameters_json FROM power_std_types").fetchall():
        p = json.loads(pjson or "{}")
        imax = float(p.get("max_i_ka", 0.5) or 0.5) * 1000.0
        vmax = float(p.get("vn_kv", p.get("vn_hv_kv", 10.0)) or 10.0) * 1000.0
        add_thermal((f"POWER:{elem}:{tname}", "power_std_types", elem, tname, elem.upper(), 2.5, 0.5, 90.0, -30.0, 75.0, 50000.0, vmax, imax, 500.0, "pandapower_std_type", ""))

    # 7. Boards (1,291 rows), OpenPLC (59 rows), Xilinx7 (7 rows)
    for plat, bid, name, mcu in cur.execute("SELECT platform, board_id, name, mcu FROM boards").fetchall():
        add_thermal((f"BOARD:{plat}:{bid}", "boards", plat, bid, "PCB-BOARD", 35.0, 10.0, 105.0, -20.0, 85.0, 5.0, 5.5, 1.0, 5.0, "platformio_board", ""))
    for board, plat in cur.execute("SELECT board, platform FROM openplc_boards").fetchall():
        add_thermal((f"PLC:{plat}:{board}", "openplc_boards", plat, board, "PLC-MODULE", 25.0, 8.0, 85.0, 0.0, 60.0, 15.0, 24.0, 2.0, 10.0, "openplc_board", ""))
    for fam, fab in cur.execute("SELECT family, fabric FROM xilinx7_fabric").fetchall():
        add_thermal((f"FPGA:{fam}:{fab}", "xilinx7_fabric", fam, fab, "BGA-FPGA", 18.0, 2.0, 100.0, -40.0, 100.0, 20.0, 3.3, 10.0, 4.0, "xilinx7_fabric", ""))

    cur.executemany("""
        INSERT OR REPLACE INTO component_thermal_specs VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)
    """, thermal_rows)
    cur.executemany("""
        INSERT OR REPLACE INTO component_spice_normalized VALUES (?,?,?,?,?,?,?,?,?,?)
    """, spice_norm_rows)

    cur.execute("CREATE INDEX IF NOT EXISTS idx_thermal_part ON component_thermal_specs(part_name)")
    cur.execute("CREATE INDEX IF NOT EXISTS idx_thermal_src ON component_thermal_specs(source_table, library)")
    cur.execute("CREATE INDEX IF NOT EXISTS idx_spice_norm_part ON component_spice_normalized(part)")
    cur.execute("CREATE INDEX IF NOT EXISTS idx_spice_norm_class ON component_spice_normalized(mna_class)")

    # 8. Unified Component Catalog (core primitives + all 29k+ DB parts in 8 UI categories)
    cur.execute("DROP TABLE IF EXISTS component_catalog")
    cur.execute("""
        CREATE TABLE component_catalog (
            part_key TEXT PRIMARY KEY,
            source_table TEXT NOT NULL,
            library TEXT NOT NULL,
            name TEXT NOT NULL,
            display_name TEXT NOT NULL,
            description TEXT,
            ui_category TEXT NOT NULL,
            mna_class TEXT NOT NULL,
            pin_count INTEGER NOT NULL DEFAULT 2,
            pin_names_json TEXT NOT NULL,
            default_value REAL NOT NULL DEFAULT 0.0,
            value_unit TEXT DEFAULT '',
            value_label TEXT DEFAULT '',
            has_editable_value INTEGER NOT NULL DEFAULT 0,
            spice_prefix TEXT DEFAULT 'X',
            is_core INTEGER NOT NULL DEFAULT 0,
            sort_order INTEGER NOT NULL DEFAULT 1000,
            tj_max_c REAL NOT NULL DEFAULT 150.0,
            rth_ja_c_per_w REAL NOT NULL DEFAULT 120.0,
            pd_max_w REAL NOT NULL DEFAULT 0.5
        )
    """)

    CORE_PARTS = [
        ("CORE:Resistor",       "core", "Core", "Resistor",       "Resistor",          "Precision Axial/SMD Resistor",        "Passives",        "resistor",         2, ["1", "2"],               1000.0, "Ohm", "Resistance",  1, "R", 10),
        ("CORE:Capacitor",      "core", "Core", "Capacitor",      "Capacitor",         "Ceramic/Electrolytic Capacitor",    "Passives",        "capacitor",        2, ["+", "-"],               10e-6,  "F",   "Capacitance", 1, "C", 20),
        ("CORE:Inductor",       "core", "Core", "Inductor",       "Inductor",          "Power/RF Inductor Coil",            "Passives",        "inductor",         2, ["1", "2"],               10e-3,  "H",   "Inductance",  1, "L", 30),
        ("CORE:Potentiometer",  "core", "Core", "Potentiometer",  "Potentiometer",     "3-Terminal Variable Divider",       "Passives",        "potentiometer",    3, ["VCC", "WIPER", "GND"],  0.5,    "",    "Wiper",       0, "R", 40),
        ("CORE:Crystal",        "core", "Core", "Crystal",        "Quartz Crystal",    "Quartz Resonator Oscillator",       "Passives",        "crystal",          2, ["X1", "X2"],             16e6,   "Hz",  "Frequency",   1, "L", 50),
        ("CORE:Fuse",           "core", "Core", "Fuse",           "Thermal Fuse",      "Overcurrent Protection Fuse",       "Passives",        "fuse",             2, ["1", "2"],               1.0,    "A",   "Trip Current",1, "R", 60),
        ("CORE:Vcc5V",          "core", "Core", "VCC 5V",         "VCC 5V Rail",       "Regulated +5V DC Supply Rail",      "Power & Sources", "vcc5v",            1, ["+5V"],                  5.0,    "V",   "Voltage",     0, "V", 10),
        ("CORE:Vcc33V",         "core", "Core", "VCC 3.3V",       "VCC 3.3V Rail",     "Regulated +3.3V DC Supply Rail",    "Power & Sources", "vcc33v",           1, ["+3V3"],                 3.3,    "V",   "Voltage",     0, "V", 20),
        ("CORE:Ground",         "core", "Core", "GND",            "Ground (GND)",      "0V Reference Ground Node",          "Power & Sources", "ground",           1, ["GND"],                  0.0,    "V",   "Ground",      0, "G", 30),
        ("CORE:FuncGen",        "core", "Core", "Pulse/Sine Gen", "Pulse/Sine Gen",    "AC Sine / Pulse Function Generator","Power & Sources", "funcgen",          1, ["OUT"],                  1.0,    "Hz",  "Frequency",   1, "V", 40),
        ("CORE:McuPin",         "core", "Core", "MCU Pin",        "MCU Pin Header",    "Bidirectional MCU GPIO/ADC/DAC Pin",  "MCU Interface",   "mcu_pin",          1, ["IO"],                   0.0,    "",    "GPIO",        0, "V", 10),
        ("CORE:Led",            "core", "Core", "LED",            "LED Indicator",     "Light Emitting Diode Indicator",    "Semiconductors",  "led",              2, ["A(+)", "K(-)"],         0.0,    "",    "",            0, "D", 10),
        ("CORE:Diode",          "core", "Core", "Diode",          "Rectifier Diode",   "PN Junction Rectifier Diode",       "Semiconductors",  "diode",            2, ["A(+)", "K(-)"],         0.7,    "V",   "Vf",          1, "D", 20),
        ("CORE:ZenerDiode",     "core", "Core", "Zener Diode",    "Zener Diode",       "Voltage Reference/Clamp Zener",     "Semiconductors",  "zener",            2, ["A(+)", "K(-)"],         5.1,    "V",   "Vz",          1, "D", 30),
        ("CORE:Varistor",       "core", "Core", "Varistor",       "MOV Varistor",      "Metal-Oxide Surge Varistor",        "Semiconductors",  "varistor",         2, ["1", "2"],               30.0,   "V",   "Vclamp",      1, "R", 40),
        ("CORE:DiodeBridge",    "core", "Core", "Bridge Rectifier","Diode Bridge",     "Full-Wave 4-Diode Bridge",          "Semiconductors",  "diode_bridge",     4, ["AC1","AC2","DC+","DC-"],0.7,    "V",   "Vf",          0, "D", 50),
        ("CORE:NpnTransistor",  "core", "Core", "NPN BJT",        "NPN Transistor",    "NPN Bipolar Junction Transistor",   "Semiconductors",  "bjt_npn",          3, ["B", "C", "E"],          0.0,    "",    "",            0, "Q", 60),
        ("CORE:PnpTransistor",  "core", "Core", "PNP BJT",        "PNP Transistor",    "PNP Bipolar Junction Transistor",   "Semiconductors",  "bjt_pnp",          3, ["B", "C", "E"],          0.0,    "",    "",            0, "Q", 70),
        ("CORE:NmosFet",        "core", "Core", "NMOS FET",       "N-Channel MOSFET",  "Enhancement N-Channel MOSFET",      "Semiconductors",  "mosfet_n",         3, ["G", "D", "S"],          2.0,    "V",   "Vth",         1, "M", 80),
        ("CORE:PmosFet",        "core", "Core", "PMOS FET",       "P-Channel MOSFET",  "Enhancement P-Channel MOSFET",      "Semiconductors",  "mosfet_p",         3, ["G", "D", "S"],          2.0,    "V",   "Vth",         1, "M", 90),
        ("CORE:Jfet",           "core", "Core", "JFET",           "N-JFET Transistor", "N-Channel Junction FET",            "Semiconductors",  "jfet_n",           3, ["G", "D", "S"],         -2.0,    "V",   "Vp",          1, "J", 100),
        ("CORE:OpAmp",          "core", "Core", "Op-Amp",         "Operational Amp",   "Differential Operational Amplifier","Analog ICs",      "opamp",            4, ["IN+","IN-","OUT","GND"],1000.0, "",    "Gain",        1, "E", 10),
        ("CORE:Comparator",     "core", "Core", "Comparator",     "Voltage Comparator","Open-Loop Voltage Comparator",      "Analog ICs",      "comparator",       4, ["IN+","IN-","OUT","GND"],5.0,    "V",   "Voh",         1, "E", 20),
        ("CORE:LinearRegulator","core", "Core", "Linear Reg",     "Linear Regulator",  "Fixed/Adjustable LDO Regulator",    "Analog ICs",      "regulator",        3, ["IN", "OUT", "GND"],     5.0,    "V",   "Vout",        1, "E", 30),
        ("CORE:Timer555",       "core", "Core", "555 Timer",      "NE555 Timer IC",    "Precision Timing Oscillator IC",    "Analog ICs",      "timer555",         4, ["TRIG","THRS","OUT","GND"],5.0,  "V",   "Vcc",         1, "X", 40),
        ("CORE:Optocoupler",    "core", "Core", "Optocoupler",    "Optoisolator",      "Galvanically Isolated Optocoupler", "Analog ICs",      "optocoupler",      4, ["LED+","LED-","COL","EM"],0.0,   "",    "",            0, "X", 50),
        ("CORE:PushButton",     "core", "Core", "Button",         "Pushbutton Switch", "Momentary Tactile Pushbutton",      "Actuators & I/O", "pushbutton",       2, ["IN", "OUT"],            0.0,    "",    "",            0, "S", 10),
        ("CORE:RelaySwitch",    "core", "Core", "Relay",          "Relay Switch",      "Electromagnetic SPST Relay",        "Actuators & I/O", "relay",            4, ["COIL+","COIL-","COM","NO"],5.0, "V",   "Vpull",       1, "K", 20),
        ("CORE:DcMotor",        "core", "Core", "DC Motor",       "DC Motor",          "Brushed Permanent-Magnet DC Motor", "Actuators & I/O", "dcmotor",          2, ["+", "-"],               0.0,    "",    "",            0, "R", 30),
        ("CORE:Buzzer",         "core", "Core", "Buzzer",         "Piezo Buzzer",      "Audio Piezo Transducer",            "Actuators & I/O", "buzzer",           2, ["+", "-"],               0.0,    "",    "",            0, "R", 40),
        ("CORE:SevenSegment",   "core", "Core", "7-Segment",      "7-Segment Display", "4-Bit BCD 7-Segment LED Display",   "Actuators & I/O", "sevenseg",         4, ["A", "B", "C", "D"],     0.0,    "",    "",            0, "R", 50),
        ("CORE:LogicAnd",       "core", "Core", "AND Gate",       "74HC08 AND Gate",   "2-Input CMOS AND Logic Gate",       "Digital Logic",   "logic_and",        3, ["A", "B", "Y"],          0.0,    "",    "",            0, "U", 10),
        ("CORE:LogicOr",        "core", "Core", "OR Gate",        "74HC32 OR Gate",    "2-Input CMOS OR Logic Gate",        "Digital Logic",   "logic_or",         3, ["A", "B", "Y"],          0.0,    "",    "",            0, "U", 20),
        ("CORE:LogicNot",       "core", "Core", "NOT Gate",       "74HC04 NOT Gate",   "CMOS Inverter Logic Gate",          "Digital Logic",   "logic_not",        2, ["IN", "OUT"],            0.0,    "",    "",            0, "U", 30),
        ("CORE:LogicXor",       "core", "Core", "XOR Gate",       "74HC86 XOR Gate",   "2-Input CMOS XOR Logic Gate",       "Digital Logic",   "logic_xor",        3, ["A", "B", "Y"],          0.0,    "",    "",            0, "U", 40),
        ("CORE:Transformer",    "core", "Core", "Transformer",    "Power Transformer", "Step-Up/Down Isolation Transformer", "Power Grid",      "power_trafo",      4, ["P1", "P2", "S1", "S2"], 0.1,    ":1",  "Turns Ratio", 1, "E", 10),
        ("CORE:PowerLine",      "core", "Core", "Power Line",     "Distribution Line", "Transmission/Distribution Line",    "Power Grid",      "power_line",       2, ["IN", "OUT"],            0.2,    "Ohm", "R/km",        1, "R", 20),
    ]

    catalog_rows = []
    for (pk, src, lib, name, disp, desc, cat, mcls, pcnt, pnames, dval, vunit, vlbl, hedit, spref, sorder) in CORE_PARTS:
        catalog_rows.append((
            pk, src, lib, name, disp, desc, cat, mcls, pcnt, json.dumps(pnames),
            dval, vunit, vlbl, hedit, spref, 1, sorder, 150.0, 120.0, 0.5
        ))

    thermal_map = {r[0]: (r[7], r[5], r[10]) for r in thermal_rows}

    def cat_for_spice(mcls, lib, part):
        if mcls in ("diode", "schottky", "zener", "varistor", "diode_bridge",
                    "bjt_npn", "bjt_pnp", "mosfet_n", "mosfet_p", "jfet_n", "jfet_p"):
            return "Semiconductors"
        if mcls in ("opamp", "comparator", "regulator", "timer555", "subckt", "vacuum_tube", "spice_native"):
            return "Analog ICs"
        if mcls == "digital_ic":
            return "Digital Logic"
        if mcls == "ferrite_core":
            return "Passives"
        return "Analog ICs"

    def cat_and_class_for_kicad(lib, sym, desc):
        ll = (lib or "").lower()
        sl = (sym or "").lower()
        dl = (desc or "").lower()
        if ll.startswith("mcu_") or "stm32" in sl or "atmega" in sl or "esp32" in sl or "pic1" in sl or "msp430" in sl or "rp2040" in sl:
            return "MCU Interface", "mcu_device"
        if "rf_module" in ll:
            return "MCU Interface", "mcu_device"
        if "reference_voltage" in ll or "battery" in ll or ll == "power":
            return "Power & Sources", "regulator"
        if "power_" in ll or "transformer" in ll or "transformer" in dl:
            return "Power Grid", "power_trafo"
        if "diode" in ll or "led" in ll or "transistor_fet" in ll or "transistor_bjt" in ll or "triac" in ll or "thyristor" in ll:
            if "bridge" in ll or "bridge" in sl:
                return "Semiconductors", "diode_bridge"
            if "zener" in dl or "zener" in sl:
                return "Semiconductors", "zener"
            if "led" in ll or "led" in sl:
                return "Semiconductors", "led"
            if "fet" in ll:
                return "Semiconductors", "mosfet_p" if ("p-ch" in dl or "pmos" in dl) else "mosfet_n"
            if "bjt" in ll:
                return "Semiconductors", "bjt_pnp" if "pnp" in dl else "bjt_npn"
            return "Semiconductors", "diode"
        if "74xx" in ll or "4xxx" in ll or "logic_" in ll or "memory_" in ll or "interface_" in ll or "cpld" in ll or "fpga" in ll:
            return "Digital Logic", "digital_ic"
        if "relay" in ll or "switch" in ll or "motor" in ll or "display" in ll or "buzzer" in ll or "connector" in ll:
            if "relay" in ll:
                return "Actuators & I/O", "relay"
            if "switch" in ll:
                return "Actuators & I/O", "pushbutton"
            if "motor" in ll:
                return "Actuators & I/O", "dcmotor"
            if "buzzer" in ll:
                return "Actuators & I/O", "buzzer"
            return "Actuators & I/O", "kicad_symbol"
        if ll == "device":
            if sl.startswith("r") and "resistor" in dl:
                return "Passives", "resistor"
            if sl.startswith("c") and "capacitor" in dl:
                return "Passives", "capacitor"
            if sl.startswith("l") and "inductor" in dl:
                return "Passives", "inductor"
            if "crystal" in sl or "crystal" in dl:
                return "Passives", "crystal"
            if "fuse" in sl or "fuse" in dl:
                return "Passives", "fuse"
            if "potentiometer" in sl or "pot" in sl:
                return "Passives", "potentiometer"
            return "Passives", "resistor"
        if "regulator" in ll or "converter_dcdc" in ll:
            return "Analog ICs", "regulator"
        if "amplifier" in ll or "opamp" in dl:
            return "Analog ICs", "opamp"
        if "comparator" in ll or "comparator" in dl:
            return "Analog ICs", "comparator"
        if "timer" in ll or "555" in sl:
            return "Analog ICs", "timer555"
        if "isolator" in ll or "opto" in dl:
            return "Analog ICs", "optocoupler"
        if "sensor" in ll or "audio" in ll or "analog" in ll or "driver" in ll:
            return "Analog ICs", "subckt"
        return "Analog ICs", "kicad_symbol"

    # SPICE normalized parts (4,230)
    for lib, part, desc, mcls, pcnt, pnames_j, stype in cur.execute("""
        SELECT n.library, n.part, COALESCE(m.description,''), n.mna_class, n.pin_count, n.pin_names_json, n.spice_type
        FROM component_spice_normalized n
        LEFT JOIN spice_models m ON m.library=n.library AND m.part=n.part
    """).fetchall():
        pk = f"SPICE:{lib}:{part}"
        tj, rja, pd = thermal_map.get(pk, (150.0, 120.0, 0.5))
        cat = cat_for_spice(mcls, lib, part)
        catalog_rows.append((
            pk, "spice_models", lib, part, f"{part} [{lib}]", desc, cat, mcls,
            max(1, min(16, int(pcnt or 2))), pnames_j or '["1","2"]',
            0.0, "", "", 0, stype[0].upper() if stype else "X", 0, 100, tj, rja, pd
        ))

    # Power std types (67)
    for elem, tname, pjson in cur.execute("SELECT element, type_name, parameters_json FROM power_std_types").fetchall():
        pk = f"POWER:{elem}:{tname}"
        tj, rja, pd = thermal_map.get(pk, (90.0, 2.5, 50000.0))
        mcls = "power_line" if elem == "line" else "power_trafo"
        pcnt = 3 if elem == "trafo3w" else (4 if elem != "line" else 2)
        pnames = ["IN", "OUT"] if elem == "line" else (["P1", "P2", "S1", "S2"] if pcnt == 4 else ["HV", "MV", "LV"])
        catalog_rows.append((
            pk, "power_std_types", elem, tname, f"{tname} [{elem}]",
            f"Power Grid {elem}: {(pjson or '')[:60]}", "Power Grid", mcls,
            pcnt, json.dumps(pnames), 0.2, "Ohm" if elem == "line" else ":1",
            "R/km" if elem == "line" else "Ratio", 1, "E", 0, 200, tj, rja, pd
        ))

    # STM32 MCUs (2,282)
    for fam, part, core, mhz, flash, ram, tmax in cur.execute(
        "SELECT family, part, core, max_mhz, flash_kb, ram_kb, temp_max_c FROM stm32_limits"
    ).fetchall():
        pk = f"STM32:{part}"
        tj, rja, pd = thermal_map.get(pk, (105.0, 52.0, 1.0))
        catalog_rows.append((
            pk, "stm32_limits", fam or "STM32", part, f"{part} [{fam}]",
            f"{core} {mhz}MHz {flash}KB Flash {ram}KB RAM", "MCU Interface", "mcu_device",
            4, '["VDD","GND","IO0","IO1"]', 3.3, "V", "VDD", 0, "U", 0, 250, tj, rja, pd
        ))

    # PlatformIO Boards (1,291)
    for plat, bid, name, mcu in cur.execute("SELECT platform, board_id, name, mcu FROM boards").fetchall():
        pk = f"BOARD:{plat}:{bid}"
        tj, rja, pd = thermal_map.get(pk, (105.0, 35.0, 5.0))
        catalog_rows.append((
            pk, "boards", plat, bid, f"{bid} [{plat}]",
            f"{name} ({mcu})", "MCU Interface", "mcu_board",
            4, '["VIN","GND","TX","RX"]', 3.3, "V", "VDD", 0, "U", 0, 300, tj, rja, pd
        ))

    # FEMM Materials (410)
    for lib_file, mat, props_json in cur.execute("SELECT library_file, material, properties_json FROM femm_materials").fetchall():
        pk = f"FEMM:{lib_file}:{mat}"
        tj, rja, pd = thermal_map.get(pk, (200.0, 10.0, 100.0))
        catalog_rows.append((
            pk, "femm_materials", lib_file, mat, f"{mat} [{lib_file}]",
            f"FEMM Magnetic Core Material ({lib_file})", "Passives", "femm_core",
            2, '["1","2"]', 1e-3, "H", "Inductance", 1, "L", 0, 350, tj, rja, pd
        ))

    # OpenPLC (59) & Xilinx7 (7)
    for plat, board in cur.execute("SELECT platform, board FROM openplc_boards").fetchall():
        pk = f"PLC:{plat}:{board}"
        tj, rja, pd = thermal_map.get(pk, (85.0, 25.0, 15.0))
        catalog_rows.append((
            pk, "openplc_boards", plat, board, f"{board} [{plat}]",
            f"OpenPLC Target ({plat})", "MCU Interface", "plc_module",
            4, '["VCC","GND","DI0","DO0"]', 24.0, "V", "VCC", 0, "U", 0, 400, tj, rja, pd
        ))
    for fam, fab, lut6, bram36, dsp48 in cur.execute("SELECT family, fabric, lut6, bram36, dsp48 FROM xilinx7_fabric").fetchall():
        pk = f"FPGA:{fam}:{fab}"
        tj, rja, pd = thermal_map.get(pk, (100.0, 18.0, 20.0))
        catalog_rows.append((
            pk, "xilinx7_fabric", fam, fab, f"{fab} [{fam}]",
            f"FPGA LUT6={lut6} BRAM={bram36} DSP={dsp48}", "Digital Logic", "fpga_fabric",
            4, '["VCCINT","GND","IO0","IO1"]', 1.0, "V", "VCCINT", 0, "U", 0, 400, tj, rja, pd
        ))

    # KiCad Symbols (20,724)
    for lib, sym, desc, pcnt in cur.execute("SELECT library, symbol, COALESCE(description,''), COALESCE(pin_count,2) FROM kicad_symbols").fetchall():
        pk = f"KICAD:{lib}:{sym}"
        tj, rja, pd = thermal_map.get(pk, (150.0, 120.0, 0.5))
        cat, mcls = cat_and_class_for_kicad(lib, sym, desc)
        pc = max(1, min(16, int(pcnt or 2)))
        pnames = [f"P{i+1}" for i in range(pc)]
        catalog_rows.append((
            pk, "kicad_symbols", lib, sym, f"{sym} [{lib}]", desc, cat, mcls,
            pc, json.dumps(pnames), 0.0, "", "", 0, "X", 0, 500, tj, rja, pd
        ))

    cur.executemany("""
        INSERT OR REPLACE INTO component_catalog VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)
    """, catalog_rows)
    cur.execute("CREATE INDEX IF NOT EXISTS idx_cat_ui ON component_catalog(ui_category, is_core DESC, sort_order ASC, name ASC)")
    cur.execute("CREATE INDEX IF NOT EXISTS idx_cat_name ON component_catalog(name)")

    conn.commit()
    t_cnt = cur.execute("SELECT COUNT(*) FROM component_thermal_specs").fetchone()[0]
    s_cnt = cur.execute("SELECT COUNT(*) FROM component_spice_normalized").fetchone()[0]
    c_cnt = cur.execute("SELECT COUNT(*) FROM component_catalog").fetchone()[0]
    print(f"Enriched components.sqlite successfully:")
    print(f"  component_thermal_specs: {t_cnt} rows")
    print(f"  component_spice_normalized: {s_cnt} rows")
    print(f"  component_catalog: {c_cnt} rows")
    conn.close()

if __name__ == "__main__":
    main()
