-- Great River gameplay API. Loaded once by MPDLL, before add-on data.
-- Keep presentation and server-only tables in the other DB/GreatRiver files.
-- Feature marker. The add-on supplies the actual river feature.
alter table Features add IsBigRiver boolean default 0;

-- Domain restrictions also work on non-river improvements.
alter table Improvements add LandPillageImmune boolean default 0;
alter table Improvements add SeaPillageImmune boolean default 0;

-- Facility classification and construction from an adjacent land tile.
alter table Improvements add GreatRiverFerry boolean default 0;
alter table Improvements add GreatRiverBridge boolean default 0;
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
