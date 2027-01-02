-- Great River gameplay API. Loaded once by MPDLL, before add-on data.
-- Keep presentation and server-only tables in the other DB/GreatRiver files.
-- Optional worker panel group (localized title key). Higher priority wins per site.
alter table Builds add BuildGroup text;
alter table Builds add BuildGroupPriority integer not null default 0;

-- Feature marker. The add-on supplies the actual river feature.
alter table Features add IsBigRiver boolean default 0;

-- Domain restrictions also work on non-river improvements.
alter table Improvements add LandPillageImmune boolean default 0;
alter table Improvements add SeaPillageImmune boolean default 0;

-- Facility classification and construction from an adjacent land tile.
alter table Improvements add GreatRiverFerry boolean default 0;
alter table Improvements add GreatRiverBridge boolean default 0;
-- 0 ordinary, 1 river wheel, 2 aqueduct. Connectivity is derived, never saved.
alter table Improvements add PolicyProductionCap integer not null default 0;
alter table Improvements add RiverWaterwork integer not null default 0;
alter table Improvements add RiverBankBuild boolean default 0;
-- River crossing rules. The add-on owns the rows, including permitted rebuilds.
alter table Improvements add RiverBridgeTier integer not null default 1;
alter table Improvements add RiverBridgeMilitary boolean not null default 0;
alter table Improvements add RiverBridgeRoute text references Routes(Type);
alter table Improvements add RiverCrossingMinDistance integer;
alter table Improvements add RiverUseUpgradePaths boolean not null default 0;
create table Improvement_RiverUpgradePaths (
    ImprovementType text not null references Improvements(Type),
    TargetImprovementType text not null references Improvements(Type),
    primary key (ImprovementType, TargetImprovementType)
);

-- Active crossings only. Defense is a percentage; gold is in whole units.
-- Cap before scaling. A zero cap disables tolls, 50 percent retains half gold.
alter table Improvements add RiverCrossingDefense integer not null default 0;
alter table Improvements add RiverBankDefense integer not null default 0;
alter table Improvements add RiverRoadGold integer not null default 0;
alter table Improvements add RiverCapitalGold integer not null default 0;
alter table Improvements add RiverLandTradeGold integer not null default 0;
alter table Improvements add RiverSeaTradeGold integer not null default 0;
alter table Improvements add RiverGoldCap integer not null default 0;
alter table Improvements add RiverGoldPercent integer not null default 100;

-- Movement and promotion rules. Percentages describe cost, not speed.
alter table Improvements add RiverRoadCostPercent integer not null default 100;
alter table Improvements add RiverEndsMovement boolean not null default 0;
alter table Units add RiverFleetStrength integer not null default 0;
alter table Units add RiverDownstreamCostPercent integer not null default 100;
alter table Units add RiverUpstreamCostPercent integer not null default 100;
alter table UnitPromotions add IgnoreRiverCurrent boolean not null default 0;
alter table UnitPromotions add IgnoreRiverFerryStop boolean not null default 0;
alter table UnitPromotions add RiverBankAttack integer not null default 0;
alter table UnitPromotions add RiverBankDefense integer not null default 0;
-- For combat on the channel use UnitPromotions_Features.Attack and Defense.

-- Great River AI and map generation. Override with UPDATE after this file.
INSERT OR IGNORE INTO Defines (Name, Value) VALUES
 ('SPGR_AI_UPGRADE_PERCENT', 50),
 ('SPGR_AI_FERRY_BENEFIT', 10),
 ('SPGR_MAP_START_BIAS', 1),
 ('SPGR_MAP_ALLOW_SHORT_FALLBACK', 1),
 ('SPGR_MAP_SMALL_BELOW', 2400),
 ('SPGR_MAP_SMALL_MIN_AREA', 80),
 ('SPGR_MAP_MIN_AREA', 180),
 ('SPGR_MAP_SMALL_MIN_LENGTH', 4),
 ('SPGR_MAP_MIN_LENGTH', 6),
 ('SPGR_MAP_SMALL_MAX_LENGTH', 8),
 ('SPGR_MAP_MAX_LENGTH', 12),
 ('SPGR_MAP_LARGE_AREA_FACTOR', 3),
 ('SPGR_MAP_AREA_QUOTA', 3),
 ('SPGR_MAP_LARGE_AREA_QUOTA', 4),
 ('SPGR_MAP_MIN_OUTLET_WATER', 8);
