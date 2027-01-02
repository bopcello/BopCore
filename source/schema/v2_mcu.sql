-- BopCore v2 MCU Pack Schema (Spec §9.1 & §14)

PRAGMA foreign_keys = ON;
PRAGMA user_version = 2;

CREATE TABLE license (
  license_id      TEXT PRIMARY KEY,
  redistributable INTEGER NOT NULL CHECK (redistributable IN (0,1)),
  notice          TEXT NOT NULL
) STRICT;

CREATE TABLE mcu_spec (
  mcu_id             TEXT PRIMARY KEY,
  name               TEXT NOT NULL,
  aliases            TEXT,
  vendor             TEXT,
  family             TEXT,
  core               TEXT,
  arch_group         TEXT,
  bit_width          INTEGER,
  clock_mhz          REAL,
  clock_max_mhz      REAL,
  flash_kb           INTEGER,
  sram_kb            INTEGER,
  vdd_min_v          REAL,
  vdd_max_v          REAL,
  vdd_nom_v          REAL,
  t_amb_min_c        REAL,
  t_amb_max_c        REAL,
  t_j_max_c          REAL,
  rth_ja_k_per_w     REAL,
  rth_jc_k_per_w     REAL,
  pd_max_w           REAL,
  engine_name        TEXT,
  emulation_tier     INTEGER,
  has_fpu            INTEGER NOT NULL DEFAULT 0 CHECK (has_fpu IN (0,1)),
  has_dsp            INTEGER NOT NULL DEFAULT 0 CHECK (has_dsp IN (0,1)),
  has_mpu            INTEGER NOT NULL DEFAULT 0 CHECK (has_mpu IN (0,1)),
  svd_url            TEXT,
  peripherals        TEXT,
  notes              TEXT,
  license_id         TEXT NOT NULL REFERENCES license
) STRICT;

CREATE TABLE mcu_register (
  mcu_id            TEXT NOT NULL REFERENCES mcu_spec,
  arch_family       TEXT,
  reg_name          TEXT NOT NULL,
  full_name         TEXT,
  category          TEXT,
  address_or_access TEXT,
  bit_width         INTEGER,
  reset_value       TEXT,
  access_perm       TEXT,
  bitfields_json    TEXT,
  doc_reference     TEXT,
  PRIMARY KEY (mcu_id, reg_name)
) STRICT;

CREATE TABLE mcu_memory_map (
  mcu_id      TEXT NOT NULL REFERENCES mcu_spec,
  region_name TEXT NOT NULL,
  base_addr   TEXT NOT NULL,
  size_bytes  INTEGER,
  access_perm TEXT,
  description TEXT,
  PRIMARY KEY (mcu_id, region_name)
) STRICT;

CREATE TABLE mcu_interrupt (
  mcu_id            TEXT NOT NULL REFERENCES mcu_spec,
  controller        TEXT,
  vector_name       TEXT NOT NULL,
  vector_addr_or_num TEXT,
  enable_reg        TEXT,
  pending_reg       TEXT,
  priority_reg      TEXT,
  clear_mechanism   TEXT,
  notes             TEXT,
  PRIMARY KEY (mcu_id, vector_name)
) STRICT;

CREATE TABLE mcu_startup_code (
  mcu_id        TEXT PRIMARY KEY REFERENCES mcu_spec,
  startup_file  TEXT,
  language      TEXT,
  reset_vector  TEXT,
  entry_symbol  TEXT,
  linker_origin TEXT,
  source_repo   TEXT,
  startup_code  TEXT
) STRICT;

CREATE TABLE mcu_pin_mux (
  mcu_id        TEXT NOT NULL REFERENCES mcu_spec,
  pin_name      TEXT NOT NULL,
  alt_function  TEXT NOT NULL,
  peripheral    TEXT,
  signal        TEXT,
  notes         TEXT,
  PRIMARY KEY (mcu_id, pin_name, alt_function)
) STRICT;

-- Board definitions (Spec §14: board tables kept distinct from part facts)
CREATE TABLE board (
  platform    TEXT NOT NULL,
  board_id    TEXT NOT NULL,
  name        TEXT NOT NULL,
  vendor      TEXT,
  mcu         TEXT,
  cpu         TEXT,
  f_cpu       TEXT,
  flash_bytes INTEGER,
  ram_bytes   INTEGER,
  frameworks  TEXT,
  url         TEXT,
  license_id  TEXT NOT NULL REFERENCES license,
  PRIMARY KEY (platform, board_id)
) STRICT;

CREATE TABLE openplc_board (
  board       TEXT NOT NULL,
  platform    TEXT NOT NULL,
  config_json TEXT NOT NULL CHECK (json_valid(config_json)),
  license_id  TEXT NOT NULL REFERENCES license,
  PRIMARY KEY (board, platform)
) STRICT;

