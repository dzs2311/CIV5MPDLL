-- =====================================================================================================================
-- SP64 Great River: server-owned runtime tables
-- =====================================================================================================================
-- These tables configure the SP64 server's Great River visuals and facility ownership. They belong to the MPDLL mod,
-- not to the Great River add-on. The add-on owns its ArtDefine rows (SP_GreatRiver_ArtDefines.sql); this file owns the
-- ship size tables and the facility marker and model tables.
-- =====================================================================================================================

-- SP64 Great River ship size (MPDLL server visual rule, option [Extras] GreatRiverShipScale):
-- per-unit-type size of a ship standing on a Great River plot, in percent of its full size:
--   100 = full size (no change), 50 = half size, 150 = 1.5 times. Valid: above 0 and at most 400.
-- A type not listed here uses the global option [Extras] GreatRiverShipScale (its default size);
-- UnitType is Units.Type (e.g. UNIT_TRIREME). The default row keeps the naval militia at full size.
-- Add or change ratios by hand here (or with your own UPDATE / INSERT OR REPLACE rows), e.g.:
--     INSERT OR REPLACE INTO SP64_GreatRiverShipScale (UnitType, Scale) VALUES ('UNIT_TRIREME', 60);
CREATE TABLE IF NOT EXISTS SP64_GreatRiverShipScale (
    UnitType TEXT NOT NULL,
    Scale REAL NOT NULL,
    PRIMARY KEY (UnitType)
);
INSERT OR IGNORE INTO SP64_GreatRiverShipScale (UnitType, Scale) VALUES ('UNIT_NAVAL_MILITIA', 100);

-- SP64 Great River ship hull envelope (MPDLL server visual rule): per-unit-type
-- model-derived Length and Beam in world units. The ship extra computes a
-- one-time auto scale from the target beam (16 world units, never enlarging:
-- min(1, 16 / Beam)); a SP64_GreatRiverShipScale row for the same UnitType is a
-- manual override and wins. For a sea ship the key is its Units.Type; for an
-- embarked land unit the key is its stock embarked art row (ART_DEF_UNIT_GALLEY,
-- ART_DEF_UNIT_GALLEON, ART_DEF_UNIT_TRANSPORT, ART_DEF_UNIT_U_POLYNESIAN_WAR_CANOE,
-- ART_DEF_UNIT_U_DANISH_LONGBOAT), because the land unit is drawn as a transport
-- ship. A type with no row here falls back to the option [Extras]
-- GreatRiverShipScale percentage (the option is not a cap on the auto size).
-- Missing rows simply fall back; the table is optional and may stay empty.
CREATE TABLE IF NOT EXISTS SP64_GreatRiverShipSize (
    UnitType TEXT NOT NULL,
    Length REAL NOT NULL,
    Beam REAL NOT NULL,
    PRIMARY KEY (UnitType)
);
-- Measured from the stock unit models (model bounds x ArtDefine_UnitMemberInfos.fScale,
-- including oars/masts; the auto scale uses Beam against the 16-unit target).
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_TRIREME', 26.85, 16.06);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_GALLEY', 24.48, 15.04);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_GALLEON', 30.04, 9.07);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_CARAVEL', 25.90, 8.09);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_FRIGATE', 42.69, 14.97);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_IRONCLAD', 38.51, 11.02);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_BATTLESHIP', 54.27, 9.86);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_CARRIER', 54.29, 14.11);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_DESTROYER', 42.40, 6.75);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_SUBMARINE', 35.93, 5.14);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_NUCLEAR_SUBMARINE', 42.46, 5.81);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('UNIT_TRANSPORT', 40.98, 10.21);
-- Embarked land units: keyed by the stock embarked art row (the transport model).
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('ART_DEF_UNIT_GALLEY', 24.48, 15.04);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('ART_DEF_UNIT_GALLEON', 30.04, 9.07);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('ART_DEF_UNIT_TRANSPORT', 40.98, 10.21);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('ART_DEF_UNIT_U_POLYNESIAN_WAR_CANOE', 24.16, 16.45);
INSERT OR IGNORE INTO SP64_GreatRiverShipSize (UnitType, Length, Beam) VALUES ('ART_DEF_UNIT_U_DANISH_LONGBOAT', 37.43, 18.21);

-- SP64 Great River facility marker (MPDLL server, [Renderer] ServerGreatRiverFacilities): explicit list of the
-- Great River facility GR2s the server may place and shadow. Model is the GR2 base name (case-insensitive). The
-- server reads this table from the database copy; when the table exists, only the GR2s listed here are facilities
-- (a missing table falls back to the legacy SPGR_* prefix). Add one row per facility asset, e.g.:
--     INSERT OR REPLACE INTO SP_GreatRiverFacilities (Model) VALUES ('SPGR_New.gr2');
CREATE TABLE IF NOT EXISTS SP_GreatRiverFacilities (
    Model TEXT NOT NULL,
    PRIMARY KEY (Model)
);
INSERT OR IGNORE INTO SP_GreatRiverFacilities (Model) VALUES ('SPGR_Stone.gr2');

-- SP64 facility model schema. GreatRiver supplies the model rows after its facility markers.
-- Renderer slots follow SP64's layout arrays. Era is a visual slot, not an Eras.ID.
-- Anchor=1 identifies catalogue assets owned by the game. Only optional
-- private meshes may opt out of preload. Shared pieces keep native ownership.
CREATE TABLE IF NOT EXISTS SP_GreatRiverModels (
 FacilityType TEXT NOT NULL, Slot INTEGER NOT NULL CHECK(Slot>=0),
 Model TEXT NOT NULL COLLATE NOCASE, Variant TEXT NOT NULL,
 Era INTEGER NOT NULL, State TEXT NOT NULL,
 Anchor INTEGER NOT NULL CHECK(Anchor IN (0,1)),
 Shared INTEGER NOT NULL CHECK(Shared IN (0,1)),
 Preload INTEGER NOT NULL DEFAULT 1 CHECK(Preload IN (0,1)),
 CastShadow INTEGER NOT NULL DEFAULT 1 CHECK(CastShadow IN (0,1)),
 PRIMARY KEY(FacilityType,Slot),
 CHECK(Anchor=0 OR (Shared=0 AND Preload=1)),
 CHECK(Shared=0 OR CastShadow=0)
);
