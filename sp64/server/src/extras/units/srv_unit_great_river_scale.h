// srv_unit_great_river_scale.h - GreatRiverShipScale, the unit extra that draws ships standing on
// a Great River plot at a fixed fraction of their size (visual addition, option [Extras]
// GreatRiverShipScale; needs ServerUnits = 1 and EnableVisualAdditions = 1 as every visual extra).
//
// Which units: ships - the sea domain, and embarked land units (their transport boats) - whose
// recorded plot carries FEATURE_SP_GREAT_RIVER.
//
// Size: the option's value is the default size in percent (1..100; 0 = off; e.g. 50 = half size,
// 100 = full size). The optional database table SP64_GreatRiverShipScale (UnitType = Units.Type,
// Scale = percent of full size, > 0 and <= 400) overrides that default per unit type; a type not
// listed uses the option's value. The MPDLL SQL ships one default row: ('UNIT_NAVAL_MILITIA', 100)
// - the naval militia keeps its full size. Add or edit rows by hand for other ratios, e.g.:
//     INSERT OR REPLACE INTO SP64_GreatRiverShipScale (UnitType, Scale) VALUES ('UNIT_TRIREME', 60);
//
// The unit is eased to its target scale over a short time (kEaseMs) whether it enters or leaves
// the river, about its root (UnitOverride::scale); a first sight starts at the target.
// In transit the EXE's XY and ordinary unit animation are unchanged. There is only a river
// water-plane override; the berth may offset a ship only before/after the position stream.
// Display only: reads the scene's tables and the feed's plot table, never calls the DLL.
#pragma once
#include <memory>
#include "srv_units_extras.h"

namespace srvextras {

std::unique_ptr<UnitExtra> MakeGreatRiverShipScale(Sp64Opt::Id id);

}  // namespace srvextras
