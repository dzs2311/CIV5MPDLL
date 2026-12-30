// GreatRiverShipScale integration at the unit-extra seam. No game or art assets required.
// Build: build_units_extras_tests.py --test test_river_ship_stock_follow (plus its usual paths).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "c5r/heightfield/heightfield.h"
#include "c5r/units/unit_scene.h"
#include "extras/units/srv_unit_great_river_scale.h"
#include "feed/srv_feed_server.h"
#include "render/srv_liveterrain_features.h"
#include "srv_options.h"

// The test build links the render units without the server's main/options code.
const Sp64Opt::Options& SrvOptions()
{
	static const Sp64Opt::Options defaults;
	return defaults;
}

namespace {

using srvunits::UnitExtrasFrame;
using srvunits::UnitExtraUnit;
using srvunits::UnitOverride;

#define CHECK(c) do { if(!(c)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #c); std::exit(1); } } while(false)

constexpr float kSeaZ = 2.0f;
constexpr float kRiverZ = 12.0f;
constexpr int kRiverPlot = 0;
constexpr int kSeaPlot = 1;
constexpr int kRiverFeature = 17;

void RequireExtra(bool ok, const std::string& why)
{
	if(!ok)
	{
		std::fprintf(stderr, "GreatRiverShipScale: %s\n", why.c_str());
		std::exit(1);
	}
}

void PublishPlots()
{
	SrvFeed::SetEnabled(true);
	srvrender::LiveTerrainFeatureArtTagSeen(kRiverFeature, "ART_DEF_FEATURE_SP_GREAT_RIVER");
	SrvFeed::BeginSnapshot(2, 1);
	auto plot = SrvFeed::EmptyRecord();
	plot.feature = kRiverFeature;
	SrvFeed::SetPlot(kRiverPlot, plot);
	SrvFeed::EndSnapshot();
}

struct Fixture
{
	c5r::heightfield::HeightGrid grid;
	std::vector<SrvFeed::UnitRecord> units{SrvFeed::UnitRecord{}};
	std::map<int32_t, std::string> types{{7, "UNIT_TRIREME"}};
	std::map<std::string, float> typeScale;
	std::unique_ptr<srvextras::UnitExtra> extra = srvextras::MakeGreatRiverShipScale(Sp64Opt::kGreatRiverShipScale);
	UnitExtrasFrame frame;
	UnitExtraUnit unit;

	Fixture()
	{
		const char ini[] = "[Renderer]\nServerUnits=1\n[Extras]\nEnableVisualAdditions=1\nGreatRiverShipScale=50\n";
		Sp64Opt::Options options;
		Sp64Opt::Parse(ini, sizeof(ini) - 1, options, [](void*, const char*) {}, nullptr);
		std::string why;
		RequireExtra(extra->configure(options, why), why);

		grid.waterZ = kSeaZ;
		grid.riverCorridors = {{{16, 0, kRiverZ, 0, 32, 0}, {76, 0, kRiverZ, 0, 32, 60}}};
		frame.grid = &grid;
		frame.width = 2;
		frame.height = 1;
		frame.units = &units;
		frame.unitTypes = &types;
		frame.greatRiverShipScale = &typeScale;
		record().id = 1;
		record().unitType = 7;
		record().domain = 0;   // sea
		record().plot = kRiverPlot;
		unit.rec = &record();
		unit.listed = true;
	}

	SrvFeed::UnitRecord& record() { return units.front(); }

	UnitOverride Draw(double tMs, UnitOverride io = {})
	{
		frame.tMs = tMs;
		++frame.frameId;
		unit.plotX = record().plot;
		unit.plotY = 0;
		std::string why;
		RequireExtra(extra->beginFrame(frame, why), why);
		RequireExtra(extra->unit(unit, io, why), why);
		return io;
	}

	UnitOverride StockRoot(double tMs, float x, int8_t facing = 0, UnitOverride io = {})
	{
		unit.walking = unit.hasRoot = true;
		unit.rootX = x;
		unit.rootY = 4;   // deliberately off the corridor centreline
		unit.facing = facing;
		return Draw(tMs, io);
	}
};

bool StockPose(const UnitOverride& io) { return !io.root && !io.heading; }
bool RaisedWater(const UnitOverride& io) { return io.riverWater && io.rootZ > kSeaZ && io.rootZ <= kRiverZ + 0.001f; }

void IdleBerthAndDeparture()
{
	Fixture f;
	f.unit.riverDock = true;
	f.unit.dockX = 32;
	f.unit.dockY = 0;
	f.unit.dockZ = kRiverZ;
	f.unit.dockYaw = 1.0f;
	const auto idle = f.Draw(0);
	CHECK(StockPose(idle) && !idle.riverWater);   // stock already owns the idle berth
	CHECK(std::fabs(idle.scale - 0.5f) < 0.001f);
	// The first EXE sample need not equal the dock position. Do not ease XY or heading from the dock.
	const auto departure = f.StockRoot(16, 40, 2);
	CHECK(StockPose(departure) && RaisedWater(departure));
	f.unit.riverDock = false;
	const auto downstream = f.StockRoot(96, 72, 2);
	CHECK(StockPose(downstream) && RaisedWater(downstream));
	// Plot ownership can switch before the physical sample has actually left the river mouth.
	f.record().plot = kSeaPlot;
	const auto mouth = f.StockRoot(112, 80, 2);
	CHECK(StockPose(mouth) && RaisedWater(mouth));
	const auto reversal = f.StockRoot(128, 64, 5);
	CHECK(StockPose(reversal) && RaisedWater(reversal));
	// Outside coverage a short Z transition is allowed, but not a lingering override or any new pose.
	UnitOverride ocean;
	for(int t = 144; t <= 1744; t += 50)
	{
		ocean = f.StockRoot(t, 124);
		CHECK(StockPose(ocean));
	}
	CHECK(!ocean.riverWater && ocean.scale == 1.0f);
}

void FreshSeaAndEmbarked()
{
	Fixture sea;
	sea.record().plot = kSeaPlot;
	const auto ocean = sea.StockRoot(0, 124);
	CHECK(StockPose(ocean) && !ocean.riverWater && ocean.scale == 1.0f);
	// A fresh boat on a sea plot can still be within the physical river footprint.
	Fixture mouth;
	mouth.record().plot = kSeaPlot;
	const auto atMouth = mouth.StockRoot(0, 80);
	CHECK(StockPose(atMouth) && RaisedWater(atMouth));
	mouth.unit.walking = false;   // a current stock root, not the walking flag, selects the moving placement path
	const auto lastSample = mouth.Draw(16);
	CHECK(StockPose(lastSample) && RaisedWater(lastSample));

	Fixture land;
	land.record().domain = 2;   // land
	const auto dry = land.StockRoot(0, 42);
	CHECK(StockPose(dry) && !dry.riverWater && dry.scale == 1.0f);
	land.record().flags |= c5r::units::kFlagEmbarked;
	const auto embarked = land.StockRoot(16, 42);
	CHECK(StockPose(embarked) && embarked.riverWater && std::fabs(embarked.rootZ - kRiverZ) < 0.001f);
}

void EarlierRootWins()
{
	Fixture f;
	CHECK(RaisedWater(f.StockRoot(0, 42)));
	UnitOverride earlier;
	earlier.root = true;
	earlier.rootX = 23;
	earlier.rootY = 17;
	earlier.rootZ = 8;
	const auto berth = f.StockRoot(16, 58, 3, earlier);
	CHECK(berth.root && berth.rootX == earlier.rootX && berth.rootY == earlier.rootY);
	CHECK(!berth.heading && !berth.riverWater && berth.rootZ == earlier.rootZ);
}

}  // namespace

int main()
{
	PublishPlots();
	IdleBerthAndDeparture();
	FreshSeaAndEmbarked();
	EarlierRootWins();
	std::puts("test_river_ship_stock_follow: PASS");
}
