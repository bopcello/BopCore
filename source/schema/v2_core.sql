-- BopCore Component & Electrothermal Database: v2 Core Schema
-- Spec: agent/BopCore_Component_DB_Spec_v2.md (SQLite >= 3.38, STRICT tables)

PRAGMA foreign_keys = ON;
PRAGMA user_version = 2;

CREATE TABLE license (
  license_id      TEXT PRIMARY KEY,    -- SPDX id, or LicenseRef-... for vendor terms
  redistributable INTEGER NOT NULL CHECK (redistributable IN (0,1)),
  notice          TEXT NOT NULL
) STRICT;

CREATE TABLE manufacturer (
  manufacturer_id INTEGER PRIMARY KEY,
  name            TEXT NOT NULL UNIQUE,
  successor_id    INTEGER REFERENCES manufacturer
) STRICT;

CREATE TABLE package (
  package_id INTEGER PRIMARY KEY,
  code       TEXT NOT NULL UNIQUE      -- 'SOD-123', 'TO-220AB'; there is no 'GENERIC'
) STRICT;

CREATE TABLE variant (
  variant_id      INTEGER PRIMARY KEY,
  manufacturer_id INTEGER NOT NULL REFERENCES manufacturer,
  mpn             TEXT NOT NULL,       -- exact orderable part number
  mpn_norm        TEXT NOT NULL,       -- upper case, separators stripped
  series          TEXT,
  package_id      INTEGER REFERENCES package,   -- NULL means unknown
  lifecycle       TEXT NOT NULL DEFAULT 'unknown'
                  CHECK (lifecycle IN ('active','nrnd','eol','obsolete','unknown')),
  UNIQUE (manufacturer_id, mpn)
) STRICT;
CREATE INDEX variant_mpn ON variant (mpn_norm);
CREATE INDEX variant_series ON variant (series);

CREATE TABLE document (
  document_id INTEGER PRIMARY KEY,
  sha256      TEXT NOT NULL UNIQUE,
  kind        TEXT NOT NULL CHECK (kind IN
              ('datasheet','errata','pcn','app_note','library','measurement')),
  revision    TEXT,
  url         TEXT,
  license_id  TEXT NOT NULL REFERENCES license
) STRICT;

CREATE TABLE quantity (
  quantity_id TEXT PRIMARY KEY,        -- 'p_diss', 'r_theta_ja', 'v_ds', 't_ambient'
  unit        TEXT NOT NULL,           -- one canonical unit per quantity
  meaning     TEXT NOT NULL
) STRICT;

CREATE TABLE condition_set (
  condition_set_id INTEGER PRIMARY KEY,
  signature        TEXT NOT NULL UNIQUE  -- canonical text of all items, for dedup
) STRICT;

CREATE TABLE condition_item (
  condition_set_id INTEGER NOT NULL REFERENCES condition_set,
  key        TEXT NOT NULL,            -- 't_case', 'v_gs', 'ref_point', 'pcb'
  value_num  REAL,
  value_text TEXT,
  PRIMARY KEY (condition_set_id, key),
  CHECK ((value_num IS NULL) <> (value_text IS NULL))
) STRICT;

CREATE TABLE pin_group (               -- one pin, a port, a supply rail
  pin_group_id INTEGER PRIMARY KEY,
  name         TEXT NOT NULL,
  aggregation  TEXT NOT NULL CHECK (aggregation IN ('each','sum'))
) STRICT;

CREATE TABLE pin (
  variant_id  INTEGER NOT NULL REFERENCES variant,
  number      TEXT NOT NULL,           -- text: BGA balls are 'A12'
  name        TEXT NOT NULL,
  electrical  TEXT NOT NULL,
  PRIMARY KEY (variant_id, number)
) STRICT;

CREATE TABLE pin_group_member (
  pin_group_id INTEGER NOT NULL REFERENCES pin_group,
  variant_id   INTEGER NOT NULL,
  number       TEXT NOT NULL,
  PRIMARY KEY (pin_group_id, variant_id, number),
  FOREIGN KEY (variant_id, number) REFERENCES pin
) STRICT;

CREATE TABLE fact (
  fact_id          INTEGER PRIMARY KEY,
  quantity_id      TEXT NOT NULL REFERENCES quantity,
  rating_class     TEXT NOT NULL CHECK (rating_class IN
                   ('abs_max','recommended','electrical','switching','thermal','mechanical')),
  status           TEXT NOT NULL CHECK (status IN
                   ('published','not_published','not_applicable','withheld')),
  min_value        REAL,
  typ_value        REAL,
  max_value        REAL,
  condition_set_id INTEGER NOT NULL REFERENCES condition_set,
  pin_group_id     INTEGER REFERENCES pin_group,   -- NULL means whole device
  tier             INTEGER NOT NULL CHECK (tier BETWEEN 0 AND 4),
  method           TEXT NOT NULL CHECK (method IN
                   ('assumed_default','imported','parser','ocr','digitised','manual','measured')),
  document_id      INTEGER REFERENCES document,
  page             INTEGER,
  locator          TEXT,               -- table or figure on that page
  reviewed_by      TEXT,
  superseded_by    INTEGER REFERENCES fact,
  CHECK ((status = 'published') =
         (min_value IS NOT NULL OR typ_value IS NOT NULL OR max_value IS NOT NULL)),
  CHECK (min_value IS NULL OR max_value IS NULL OR min_value <= max_value),
  CHECK (typ_value IS NULL OR
         ((min_value IS NULL OR min_value <= typ_value) AND
          (max_value IS NULL OR typ_value <= max_value))),
  CHECK (tier < 2 OR (document_id IS NOT NULL AND page IS NOT NULL)),
  CHECK (tier < 3 OR reviewed_by IS NOT NULL),
  CHECK (method <> 'assumed_default' OR tier = 0)
) STRICT;

CREATE TABLE fact_applies (            -- one datasheet row can cover many variants
  fact_id    INTEGER NOT NULL REFERENCES fact,
  variant_id INTEGER NOT NULL REFERENCES variant,
  PRIMARY KEY (variant_id, fact_id)
) STRICT, WITHOUT ROWID;

CREATE INDEX fact_applies_fact ON fact_applies (fact_id);
CREATE INDEX fact_lookup ON fact (quantity_id, rating_class, condition_set_id, superseded_by);

CREATE VIEW conflict AS                -- derived, never hand-flagged
SELECT a.variant_id, f.quantity_id, f.rating_class, f.condition_set_id, f.pin_group_id,
       COUNT(*) AS n
FROM fact_applies a JOIN fact f USING (fact_id)
WHERE f.superseded_by IS NULL
GROUP BY 1,2,3,4,5
HAVING COUNT(DISTINCT format('%s|%!.15g|%!.15g|%!.15g',
              f.status, f.min_value, f.typ_value, f.max_value)) > 1;

CREATE TABLE model (
  model_id   INTEGER PRIMARY KEY,
  sha256     TEXT NOT NULL UNIQUE,
  language   TEXT NOT NULL,
  encrypted  INTEGER NOT NULL CHECK (encrypted IN (0,1)),
  license_id TEXT NOT NULL REFERENCES license
) STRICT;

CREATE TABLE model_binding (
  model_id     INTEGER NOT NULL REFERENCES model,
  variant_id   INTEGER NOT NULL REFERENCES variant,
  pin_map_json TEXT NOT NULL CHECK (json_valid(pin_map_json)),
  PRIMARY KEY (model_id, variant_id)
) STRICT;

CREATE TABLE model_check (
  model_id      INTEGER NOT NULL REFERENCES model,
  gate          TEXT NOT NULL CHECK (gate IN
                ('safe','syntax','deps','dc','tran','ac','temp','correlated')),
  simulator     TEXT NOT NULL,
  sim_version   TEXT NOT NULL,
  result        TEXT NOT NULL CHECK (result IN ('pass','fail','not_run','not_applicable')),
  report_sha256 TEXT,
  PRIMARY KEY (model_id, gate, simulator, sim_version),
  CHECK (result <> 'pass' OR report_sha256 IS NOT NULL)
) STRICT;

CREATE TABLE thermal_network (
  network_id       INTEGER PRIMARY KEY,
  variant_id       INTEGER NOT NULL REFERENCES variant,
  topology         TEXT NOT NULL CHECK (topology IN ('foster','cauer')),
  to_node          TEXT NOT NULL CHECK (to_node IN ('case','lead','ambient')),
  condition_set_id INTEGER NOT NULL REFERENCES condition_set,
  document_id      INTEGER NOT NULL REFERENCES document
) STRICT;

CREATE TABLE thermal_stage (
  network_id  INTEGER NOT NULL REFERENCES thermal_network,
  stage       INTEGER NOT NULL,
  r_k_per_w   REAL NOT NULL CHECK (r_k_per_w > 0),
  c_j_per_k   REAL NOT NULL CHECK (c_j_per_k > 0),
  PRIMARY KEY (network_id, stage)
) STRICT;

CREATE TABLE curve (
  curve_id         INTEGER PRIMARY KEY,
  variant_id       INTEGER NOT NULL REFERENCES variant,
  x_quantity       TEXT NOT NULL REFERENCES quantity,
  y_quantity       TEXT NOT NULL REFERENCES quantity,
  x_scale          TEXT NOT NULL CHECK (x_scale IN ('linear','log10')),
  y_scale          TEXT NOT NULL CHECK (y_scale IN ('linear','log10')),
  points           BLOB NOT NULL,      -- little-endian float32 (x,y) pairs, x ascending
  y_uncertainty    REAL NOT NULL CHECK (y_uncertainty >= 0),  -- fraction
  condition_set_id INTEGER NOT NULL REFERENCES condition_set,
  document_id      INTEGER NOT NULL REFERENCES document,
  page             INTEGER NOT NULL
) STRICT;

-- Coverage report view (replaces row-count assertions per Spec §12)
CREATE VIEW v_coverage_by_tier AS
SELECT f.quantity_id, f.tier, COUNT(DISTINCT a.variant_id) AS variants
FROM fact f JOIN fact_applies a USING (fact_id)
WHERE f.superseded_by IS NULL AND f.status = 'published'
GROUP BY 1, 2
ORDER BY 1, 2;

-- Generic templates kept separate from manufacturer parts (Spec §4.2)
CREATE TABLE generic_template (
  template_id         TEXT PRIMARY KEY,
  display_name        TEXT NOT NULL,
  category            TEXT NOT NULL,
  mna_class           TEXT NOT NULL,
  description         TEXT NOT NULL,
  default_params_json TEXT NOT NULL CHECK (json_valid(default_params_json))
) STRICT;

-- Search helper table (prefix / normalized exact MPN lookup)
CREATE TABLE variant_alias (
  alias_norm TEXT NOT NULL,
  variant_id INTEGER NOT NULL REFERENCES variant,
  source     TEXT NOT NULL,
  PRIMARY KEY (alias_norm, variant_id)
) STRICT;

