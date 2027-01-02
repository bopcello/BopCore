-- BopCore v2 Models Pack Schema (per-licence isolation per Spec §9.1 & §11)

PRAGMA foreign_keys = ON;
PRAGMA user_version = 2;

CREATE TABLE license (
  license_id      TEXT PRIMARY KEY,
  redistributable INTEGER NOT NULL CHECK (redistributable IN (0,1)),
  notice          TEXT NOT NULL
) STRICT;

CREATE TABLE model (
  model_id   INTEGER PRIMARY KEY,
  sha256     TEXT NOT NULL UNIQUE,
  library    TEXT NOT NULL,
  name       TEXT NOT NULL,
  language   TEXT NOT NULL,
  encrypted  INTEGER NOT NULL CHECK (encrypted IN (0,1)),
  pin_count  INTEGER NOT NULL CHECK (pin_count > 0),
  netlist    TEXT NOT NULL,
  license_id TEXT NOT NULL REFERENCES license
) STRICT;

CREATE TABLE model_check (
  model_id      INTEGER NOT NULL REFERENCES model,
  gate          TEXT NOT NULL CHECK (gate IN
                ('safe','syntax','deps','dc','tran','ac','temp','correlated')),
  simulator     TEXT NOT NULL,
  sim_version   TEXT NOT NULL,
  result        TEXT NOT NULL CHECK (result IN ('pass','fail','not_run','not_applicable')),
  report_sha256 TEXT,
  detail        TEXT,
  PRIMARY KEY (model_id, gate, simulator, sim_version),
  CHECK (result <> 'pass' OR report_sha256 IS NOT NULL)
) STRICT;

