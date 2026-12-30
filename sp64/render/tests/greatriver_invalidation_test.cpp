// A goody-hut improvement may change rill eligibility without changing the
// Great River's geometry. This key split keeps ruin consumption from
// invalidating the solved river, mesh and terrain.
#include "../../server/src/render/srv_greatriver.h"
#include <cassert>
#include <cstdio>

using namespace srvrender;
using namespace srvrender::greatriver;

static SrvFeed::PlotRecord riverPlot()
{
	SrvFeed::PlotRecord r;
	std::memset(&r, 0, sizeof(r));
	r.known = 1;
	r.plotType = 2;
	r.terrain = 0;
	r.route = -1;
	r.resource = -1;
	r.improvement = 47;   // e.g. IMPROVEMENT_ANCIENT_RUINS
	return r;
}

int main()
{
	LiveTerrainFeatureArtTagSeen(7, "ART_DEF_FEATURE_SP_GREAT_RIVER");
	SrvFeed::PlotRecord plots[2] = {riverPlot(), riverPlot()};
	plots[0].feature = 7;
	plots[1].feature = 7;
	plots[1].improvement = -1;
	assert(IsGreatRiver(plots[0]) && IsGreatRiver(plots[1]));
	assert(RillEligible(plots[0]) == false && RillEligible(plots[1]) == true);
	assert(GreatRiverMaskHash(plots, 2, 2, false) == GreatRiverMaskHash(plots, 2, 2, false));
	const uint32_t before = GreatRiverMaskHash(plots, 2, 2, false);
	const uint32_t rillBefore = GreatRiverRillMaskHash(plots, 2);
	plots[0].improvement = -1;
	assert(GreatRiverMaskHash(plots, 2, 2, false) == before);
	assert(GreatRiverRillMaskHash(plots, 2) != rillBefore);
	std::puts("greatriver_invalidation_test: PASS");
	return 0;
}
