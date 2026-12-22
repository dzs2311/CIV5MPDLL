-- Generic promotion trigger and turn effects.
-- Single-value triggers are columns on UnitPromotions; multi-row effects live
-- in the two UnitPromotions_* child tables below.

alter table UnitPromotions add UnitCreatedTargetPromotion text default null references UnitPromotions(Type);
alter table UnitPromotions add UnitCreatedRequireUnitClass text default null references UnitClasses(Type);
alter table UnitPromotions add UnitCreatedCombatStrengthChange integer default 0;
alter table UnitPromotions add UnitCreatedRangedCombatStrengthChange integer default 0;

alter table UnitPromotions add TeamMeetRequireUnitClass text default null references UnitClasses(Type);
alter table UnitPromotions add TeamMeetCombatStrengthChange integer default 0;
alter table UnitPromotions add TeamMeetRangedCombatStrengthChange integer default 0;

alter table UnitPromotions add RangeAttackNonEnemyTargets boolean default 0;
alter table UnitPromotions add RangeAttackNonLethal boolean default 0;
alter table UnitPromotions add RangeAttackExperiencePerHit integer default 0;
alter table UnitPromotions add RangeAttackYieldType text default null references Yields(Type);
alter table UnitPromotions add RangeAttackYieldFormula text default null references LuaFormula(Type);
alter table UnitPromotions add RangeAttackYieldScale text not null default '';

alter table UnitPromotions add CanRebaseAnyOwnedCity boolean default 0;
alter table UnitPromotions add RestoreMovesOnRebase boolean default 0;

alter table UnitPromotions add UnitNameKey text default '';
alter table UnitPromotions add UnitNameExcludeUnitType text default null references Units(Type);
alter table UnitPromotions add UnitNamePriority integer default 0;

create table UnitPromotions_ImprovementTurnEffects (
    PromotionType text references UnitPromotions(Type),
    ImprovementType text references Improvements(Type),
    EffectType text default '',
    YieldType text references Yields(Type),
    BaseStat text default 'FIXED',
    Divisor integer default 1,
    Value integer default 0,
    Formula text references LuaFormula(Type)
);

create table UnitPromotions_BattleEffects (
    PromotionType text references UnitPromotions(Type),
    Trigger text not null default 'ATTACKER' check (Trigger in ('ATTACKER', 'DEFENDER')),
    BattleType text references BattleTypes(Type),
    RequireNotCity boolean default 0,
    SetOpponentMoves integer default -1,
    HealSelf integer default -1,
    AddMoves integer default -1,
    OverflowResearchScale text not null default '',
    OverflowResearchFormula text references LuaFormula(Type)
);

-- Damaged-HP combat curves.  A promotion can point at one curve and use it
-- for combat strength, extra battle damage, or both.  FormulaType currently
-- supports TAN_ORIGINAL (the original 100*tan(pi/2*(lost+shift)) curve) and
-- RATIONAL (MaxBonus * N / (N + K*(1-lost)^B), N = lost^A + C*lost^E).
create table UnitCombat_DamagedCurves (
    Type text primary key,
    FormulaType text not null default 'TAN_ORIGINAL',
    MaxBonus integer not null default 16383,
    Shift float not null default 0.01,
    Scale float not null default 100.0,
    A float not null default 0.0,
    E float not null default 0.0,
    C float not null default 0.0,
    B float not null default 0.0,
    K float not null default 0.0
);

create table UnitPromotions_DamagedCombat (
    PromotionType text primary key references UnitPromotions(Type),
    CurveType text not null references UnitCombat_DamagedCurves(Type),
    Combat boolean not null default 1,
    ExtraDamage boolean not null default 0,
    ExtraDamageCap integer not null default 0
);
