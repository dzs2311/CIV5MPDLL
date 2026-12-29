// srv_unit_great_river_scale.h - GreatRiverShipScale, the unit extra that draws ships standing on
// a Great River plot at a fixed fraction of their size (visual addition, option [Extras]
// GreatRiverShipScale; needs ServerUnits = 1 and EnableVisualAdditions = 1 as every visual extra).
//
// Which units: ships - the sea domain, and embarked land units (their transport boats) - whose
// recorded plot carries FEATURE_SP_GREAT_RIVER. A unit type named in the database table
// SP64_GreatRiverNoShrink (column UnitType = Units.Type) keeps its full size; the table is
// optional and empty by default, so out of the box every ship shrinks. Add a row by hand to
// exempt a type, e.g.: INSERT INTO SP64_GreatRiverNoShrink (UnitType) VALUES ('UNIT_NAVAL_MILITIA');
//
// The size is the option's value in percent (1..99; 0 = off); the unit is eased to it over a short
// time (kEaseMs) whether it enters or leaves the river, about its root (UnitOverride::scale).
// Display only: reads the scene's tables and the feed's plot table, never calls the DLL.
#pragma once
#include <memory>
#include "srv_units_extras.h"

namespace srvextras {

std::unique_ptr<UnitExtra> MakeGreatRiverShipScale(Sp64Opt::Id id);

}  // namespace srvextras
