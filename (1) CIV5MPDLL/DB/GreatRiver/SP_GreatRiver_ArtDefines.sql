-- =====================================================================================================================
-- SP64 Great River: one-ship embarked transport art rows
-- =====================================================================================================================
-- The stock ART_DEF_UNIT_GALLEY / ART_DEF_UNIT_GALLEON / ART_DEF_UNIT_TRANSPORT /
-- ART_DEF_UNIT_U_POLYNESIAN_WAR_CANOE / ART_DEF_UNIT_U_DANISH_LONGBOAT rows have NumMembers = 2, so an embarked land
-- unit draws two transport ships. The server's units core (srv_units_core.cpp) swaps an embarked unit on a Great River
-- plot to these single-member rows; ordinary sea embarkation still uses the stock two-ship rows.
--
-- These rows MUST be inserted with SQL (or with <Row> XML under the ArtDefine_* table names), not with the stock art
-- file schema: the old SP_GreatRiver_ArtDefines.xml used <GameData><UnitArtInfos><UnitArtInfo>, and the engine's
-- UpdateDatabase XML serializer rejects that ("Database::XMLSerializer (DB/GreatRiver/SP_GreatRiver_ArtDefines.xml):
-- 'Row' or 'Delete' expected, got 'UnitArtInfo'") and inserts nothing. Because of that the five art rows never existed
-- and a unit embarked on a Great River plot drew no model at all (its art_row pointed at a missing row).
--
-- The rows are derived from the stock rows so DamageStates matches the ship's models (1 for Galley / Galleon /
-- Transport, 3 for War Canoe / Longboat). Formation is NULL (the built-in Default), as for the stock single-member
-- ships (e.g. Frigate): the stock TwoBigGuns formation is laid out for two figures.
--
-- Keep the art row names in sync with srv_units_core.cpp (ART_DEF_UNIT_SP_RIVER_TRANSPORT_*).
-- =====================================================================================================================

INSERT OR REPLACE INTO ArtDefine_UnitInfos (Type, DamageStates, Formation)
SELECT 'ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY', DamageStates, NULL
FROM ArtDefine_UnitInfos WHERE Type = 'ART_DEF_UNIT_GALLEY';

INSERT OR REPLACE INTO ArtDefine_UnitInfos (Type, DamageStates, Formation)
SELECT 'ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEON', DamageStates, NULL
FROM ArtDefine_UnitInfos WHERE Type = 'ART_DEF_UNIT_GALLEON';

INSERT OR REPLACE INTO ArtDefine_UnitInfos (Type, DamageStates, Formation)
SELECT 'ART_DEF_UNIT_SP_RIVER_TRANSPORT_TRANSPORT', DamageStates, NULL
FROM ArtDefine_UnitInfos WHERE Type = 'ART_DEF_UNIT_TRANSPORT';

INSERT OR REPLACE INTO ArtDefine_UnitInfos (Type, DamageStates, Formation)
SELECT 'ART_DEF_UNIT_SP_RIVER_TRANSPORT_WAR_CANOE', DamageStates, NULL
FROM ArtDefine_UnitInfos WHERE Type = 'ART_DEF_UNIT_U_POLYNESIAN_WAR_CANOE';

INSERT OR REPLACE INTO ArtDefine_UnitInfos (Type, DamageStates, Formation)
SELECT 'ART_DEF_UNIT_SP_RIVER_TRANSPORT_LONGBOAT', DamageStates, NULL
FROM ArtDefine_UnitInfos WHERE Type = 'ART_DEF_UNIT_U_DANISH_LONGBOAT';

DELETE FROM ArtDefine_UnitInfoMemberInfos WHERE UnitInfoType IN (
	'ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY',
	'ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEON',
	'ART_DEF_UNIT_SP_RIVER_TRANSPORT_TRANSPORT',
	'ART_DEF_UNIT_SP_RIVER_TRANSPORT_WAR_CANOE',
	'ART_DEF_UNIT_SP_RIVER_TRANSPORT_LONGBOAT'
);

INSERT INTO ArtDefine_UnitInfoMemberInfos (UnitInfoType, UnitMemberInfoType, NumMembers)
VALUES ('ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY', 'ART_DEF_UNIT_MEMBER_GALLEY', 1);

INSERT INTO ArtDefine_UnitInfoMemberInfos (UnitInfoType, UnitMemberInfoType, NumMembers)
VALUES ('ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEON', 'ART_DEF_UNIT_MEMBER_GALLEON', 1);

INSERT INTO ArtDefine_UnitInfoMemberInfos (UnitInfoType, UnitMemberInfoType, NumMembers)
VALUES ('ART_DEF_UNIT_SP_RIVER_TRANSPORT_TRANSPORT', 'ART_DEF_UNIT_MEMBER_TRANSPORT', 1);

INSERT INTO ArtDefine_UnitInfoMemberInfos (UnitInfoType, UnitMemberInfoType, NumMembers)
VALUES ('ART_DEF_UNIT_SP_RIVER_TRANSPORT_WAR_CANOE', 'ART_DEF_UNIT_MEMBER_U_POLYNESIAN_WAR_CANOE', 1);

INSERT INTO ArtDefine_UnitInfoMemberInfos (UnitInfoType, UnitMemberInfoType, NumMembers)
VALUES ('ART_DEF_UNIT_SP_RIVER_TRANSPORT_LONGBOAT', 'ART_DEF_UNIT_MEMBER_U_DANISH_LONGBOAT', 1);
