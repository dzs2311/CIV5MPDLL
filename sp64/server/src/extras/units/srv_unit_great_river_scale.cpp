// srv_unit_great_river_scale.cpp - GreatRiverShipScale (see the header).
#include "srv_unit_great_river_scale.h"
#include "srv_river_ship_motion.h"
#include "srv_river_placement.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "c5r/arc/arc.h"
#include "c5r/heightfield/heightfield.h"
#include "c5r/units/placement.h"
#include "c5r/units/unit_scene.h"
#include "render/srv_liveterrain_features.h"

namespace srvextras {

namespace cu = c5r::units;
using srvunits::UnitExtraUnit;
using srvunits::UnitExtrasFrame;
using srvunits::UnitOverride;

namespace {

constexpr double kEaseMs = 300.0;
constexpr double kDockMs = 190.0;
constexpr float kDockMaxOffset = 30.0f;
constexpr float kWaterEpsilon = 0.001f;
constexpr float kWetEdge = 8.0f;
const char* const kGreatRiverFeature = "FEATURE_SP_GREAT_RIVER";
using river_motion::Point;

// The corridor supplies an approximate water footprint, never ship XY or
// heading. Fade its contribution continuously across the banks. Use the
// nearest covered segment by signed bank distance so junctions don't lock a
// ship to the stem it entered on. Positions can be on either side of a wrap.
float MovingWater(const c5r::heightfield::HeightGrid& g, Point p)
{
	float bank = kWetEdge, height = g.waterZ;
	const float period = g.wrapX ? c5r::arc::worldWidth(g) : 0.0f;
	for(const auto& path : g.riverCorridors)
		for(size_t i=1; i<path.size(); ++i)
		{
			const auto& a = path[i-1];
			const auto& b = path[i];
			const float x = period > 0 ? a.x+std::remainder(p.x-a.x,period) : p.x;
			const float margin = (std::max)(a.width,b.width)*0.5f + kWetEdge;
			if(x < (std::min)(a.x,b.x)-margin || x > (std::max)(a.x,b.x)+margin ||
			   p.y < (std::min)(a.y,b.y)-margin || p.y > (std::max)(a.y,b.y)+margin)
				continue;
			const float dx = b.x-a.x, dy = b.y-a.y, len2 = dx*dx+dy*dy;
			if(len2 <= 1e-8f) continue;
			const float t = river_motion::Clamp01(((x-a.x)*dx+(p.y-a.y)*dy)/len2);
			const float d = std::hypot(x-(a.x+dx*t),p.y-(a.y+dy*t))-(a.width+(b.width-a.width)*t)*0.5f;
			if(d < bank)
			{
				bank = d;
				height = a.z + (b.z-a.z)*t;
			}
		}
	return g.waterZ+(height-g.waterZ)*river_motion::Ease((kWetEdge-bank)/(2*kWetEdge));
}

inline int64_t KeyOf(int32_t owner, int32_t id)
{
	return ((int64_t)owner << 32) | (uint32_t)id;
}

class GreatRiverShipScale : public UnitExtra
{
public:
	explicit GreatRiverShipScale(Sp64Opt::Id id) : m_id(id) {}

	const char* name() const override { return "GreatRiverShipScale"; }
	Sp64Opt::Id id() const override { return m_id; }
	Sp64Opt::ExtraState state(const Sp64Opt::Options& o) const override { return Sp64Opt::Extra(o, m_id); }

	bool configure(const Sp64Opt::Options& o, std::string& why) override
	{
		if(m_id >= Sp64Opt::kCount || strcmp(Sp64Opt::Definition(m_id).key, name()) != 0)
		{
			why = "its option row is not GreatRiverShipScale";
			return false;
		}
		// the option value is the default size in percent of full size (read once; configure runs only while the
		// extra is on). 1..100: 100 = full size by default (only the database table's rows then change a unit's size).
		const int pct = Sp64Opt::Extra(o, m_id).value;
		if(pct <= 0 || pct > 100)
		{
			why = "GreatRiverShipScale = " + std::to_string(pct) + " is not a size in 1..100 percent";
			return false;
		}
		m_scale = static_cast<float>(pct) / 100.0f;
		m_note = "ships on a Great River plot: default size " + std::to_string(pct) +
		         "% of full size (GreatRiverShipScale = " + std::to_string(pct) + "); per-type rows in SP64_GreatRiverShipScale override it";
		return true;
	}

	bool takeNote(std::string& line) override
	{
		if(m_note.empty())
			return false;
		line.swap(m_note);
		m_note.clear();
		return true;
	}

	void onBatch(const SrvFeed::Batch& b) override
	{
		if(b.unitTableGen != m_tableGen)
		{
			m_tableGen = b.unitTableGen;
			m_states.clear();   // a load or a reset: the per-unit easing starts over
			m_autoScale.clear();   // the per-type auto size is computed once per table generation
		}
		for(const auto& e:b.events)
			if(e.kind==SrvFeed::kUnitTeleported || e.kind==SrvFeed::kUnitRebased || e.kind==SrvFeed::kUnitDestroyed)
				m_states.erase(KeyOf(e.a[0],e.a[1]));
		if(m_plots.empty() || b.snapshotGen != m_plotGen || !b.changedPlots.empty())
		{
			std::vector<SrvFeed::PlotRecord> plots;
			uint32_t gen = 0, w = 0, h = 0;
			SrvFeed::CopyPlots(plots, gen, w, h);
			if(!plots.empty())
			{
				m_plots.swap(plots);
				m_plotGen = gen;
				m_plotW = w;
				m_plotH = h;
			}
		}
	}

	bool beginFrame(const UnitExtrasFrame& f, std::string& why) override
	{
		if(!f.units)
		{
			why = "the scene gives no unit table";
			return false;
		}
		if(!f.unitTypes || !f.greatRiverShipScale)
		{
			why = "the scene gives no unit type table";
			return false;
		}
		if(m_plots.empty())
		{
			// first frame before any batch carried a snapshot: read the published table now
			std::vector<SrvFeed::PlotRecord> plots;
			uint32_t gen = 0, w = 0, h = 0;
			SrvFeed::CopyPlots(plots, gen, w, h);
			if(!plots.empty())
			{
				m_plots.swap(plots);
				m_plotGen = gen;
				m_plotW = w;
				m_plotH = h;
			}
		}
		if(f.tMs < m_now)
			m_states.clear();   // the frame clock went back (a new composite)
		m_now = f.tMs;
		m_grid = f.grid;
		m_unitTypes = f.unitTypes;
		m_typeScale = f.greatRiverShipScale;
		m_typeSize = f.greatRiverShipSize;
		m_haveTypes = true;
		++m_frame;
		// units not offered for two frames in a row are gone (removed, or not in the table): forget their easing
		for(auto it = m_states.begin(); it != m_states.end();)
		{
			if(it->second.seen + 2 < m_frame)
				it = m_states.erase(it);
			else
				++it;
		}
		return true;
	}

	bool unit(const UnitExtraUnit& u, UnitOverride& io, std::string& why) override
	{
		(void)why;
		if(!u.rec) return true;
		const SrvFeed::UnitRecord& r = *u.rec;
		const auto key = KeyOf(r.owner, r.id);
		const bool boat = r.domain == 0 || (r.flags & cu::kFlagEmbarked);
		if(!m_haveTypes || !boat || u.heldInFight || (r.flags & (cu::kFlagDead | cu::kFlagDelayedDeath)))
		{
			m_states.erase(key);
			return true;
		}
		const bool onRiver = OnGreatRiver(r);
		const Point raw{u.rootX,u.rootY};
		const float stockWater = m_grid ? m_grid->waterZ : 0;
		const float water = m_grid && u.hasRoot && !io.root ? MovingWater(*m_grid,raw) : stockWater;
		const bool nearWater = std::fabs(water-stockWater)>kWaterEpsilon;
		auto found = m_states.find(key);
		if(!onRiver && !u.riverDock && !nearWater && found == m_states.end()) return true;
		UnitState& st = found == m_states.end() ? m_states[key] : found->second;
		const bool firstSeen = st.seen == 0;
		const float dt = firstSeen ? 0 : static_cast<float>((std::min)(m_now-st.lastMs,100.0));
		st.seen = m_frame;
		st.lastMs = m_now;
		st.active = false;
		if(io.root)
		{
			// Earlier extras own their berths. Do not retain their stale poses.
			st.motion = Motion();
		}
		else
		{
			Motion& m = st.motion;
			if(u.hasRoot)
			{
				const bool hadWater = m.fromSample || m.parked;
				m.fromSample = true;
				m.parked = false;
				m.dockAt = -1;
				m.drawn = raw;
				m.z += (water-m.z)*(hadWater ? -std::expm1(-dt/45.0f) : 1.0f);
				st.active = std::fabs(water-m.z)>kWaterEpsilon;
				if(!st.active) m.z=water;
				if(m_grid && std::fabs(m.z-stockWater)>kWaterEpsilon)
				{
					// Deliberately leave XY and heading to the ordinary unit
					// renderer. The UI consumes the same EXE position sample.
					io.rootZ=m.z;
					io.riverWater=true;
				}
			}
			else if(!u.hasRoot && u.walking && m.parked)
			{
				// The move notification can arrive a frame before its first XY.
				DrawBerth(m,io);
			}
			else if(!u.hasRoot && u.riverDock)
			{
				const Point dock{u.dockX,u.dockY};
				if(m.fromSample && river_motion::Dist(dock,m.drawn)<kDockMaxOffset)
				{
					if(m.dockAt<0)
					{
						m.dockAt=m_now;
						m.dockFrom=m.drawn;
						m.dockZ=m.z;
					}
					const float f=river_motion::Ease(static_cast<float>((m_now-m.dockAt)/kDockMs));
					m.drawn=river_motion::Mix(m.dockFrom,dock,f);
					m.z=m.dockZ+(u.dockZ-m.dockZ)*f;
					st.active=f<1;
					if(st.active) DrawBerth(m,io);
				}
				if(!st.active)
				{
					m=Motion();
					m.drawn=dock;
					m.z=u.dockZ;
				}
				m.parked=true;
			}
			else if(!u.hasRoot)
				m=Motion();
		}

		const float target = onRiver ? ScaleFor(r,u) : 1.0f;
		if(firstSeen) st.from=st.target=target;
		else if(target!=st.target)
		{
			st.from=EvalAt(st,m_now);
			st.target=target;
			st.since=m_now;
		}
		const float cur=EvalAt(st,m_now);
		if(cur<0.9995f || cur>1.0005f)
		{
			io.scale=cur;
			m_c.scaled++;
		}
		if(!onRiver && !u.riverDock && !nearWater && !st.active && !st.motion.parked && cur==st.target)
			m_states.erase(key);
		return true;
	}

	bool animating() const override
	{
		for(const auto& kv:m_states)
			if(kv.second.active || EvalAt(kv.second,m_now)!=kv.second.target) return true;
		return false;
	}

	struct Counts
	{
		uint64_t scaled = 0;
	};
	Counts m_c;

private:
	struct Motion
	{
		Point drawn, dockFrom;
		float z=0, dockZ=0;
		double dockAt=-1;
		bool fromSample=false, parked=false;
	};
	struct UnitState
	{
		Motion motion;
		uint64_t seen=0;
		double lastMs=0, since=-1;
		float from=1, target=1;
		bool active=false;
	};

	static void DrawBerth(const Motion& m, UnitOverride& io)
	{
		io.root=true;
		io.rootX=m.drawn.x;
		io.rootY=m.drawn.y;
		io.rootZ=m.z;
		io.riverWater=true;
	}

	static float EvalAt(const UnitState& s, double now)
	{
		if(s.since < 0.0 || s.from == s.target)
			return s.target;
		double t = (now - s.since) / (double)kEaseMs;
		if(!(t < 1.0))
			return s.target;
		if(t < 0.0)
			t = 0.0;
		const float f = static_cast<float>(t * t * (3.0 - 2.0 * t));
		return s.from + (s.target - s.from) * f;
	}

	// The target scale of a ship on the river: the option's default, overridden by a row of the database table
	// SP64_GreatRiverShipScale for its unit type (Scale in percent of full size: 100 = full, 50 = half, 150 = 1.5x).
	float ScaleFor(const SrvFeed::UnitRecord& r, const UnitExtraUnit& u)
	{
		if(m_typeScale && !m_typeScale->empty() && m_unitTypes)
		{
			const auto t = m_unitTypes->find(r.unitType);
			if(t != m_unitTypes->end())
			{
				const auto o = m_typeScale->find(t->second);
				if(o != m_typeScale->end())
					return o->second;
			}
		}
		// Auto size once per model from the measured beam: target beam 16 world
		// units, never enlarging. Sea ships are keyed by UnitType; an embarked
		// land unit is keyed by its stock embarked art row (the transport ship
		// model, e.g. ART_DEF_UNIT_GALLEY). A manual SP64_GreatRiverShipScale
		// row above still wins; without a size row the option default is kept.
		// The option default is NOT a cap on the auto size: the old 50% option
		// used to halve every ship even when its beam was already below 16.
		std::string key;
		if((r.flags & cu::kFlagEmbarked) != 0)
		{
			if(u.artRow)
				key = u.artRow;
		}
		else if(m_unitTypes)
		{
			const auto t = m_unitTypes->find(r.unitType);
			if(t != m_unitTypes->end())
				key = t->second;
		}
		if(!key.empty())
		{
			const auto cached = m_autoScale.find(key);
			if(cached != m_autoScale.end())
				return cached->second;
			float value = m_scale;
			if(m_typeSize && !m_typeSize->empty())
			{
				const auto o = m_typeSize->find(key);
				if(o != m_typeSize->end() && o->second.second > 0.0f)
					value = river_placement::beamScale(o->second.second, m_scale);
			}
			m_autoScale[key] = value;
			return value;
		}
		return m_scale;
	}

	// The recorded plot carries FEATURE_SP_GREAT_RIVER (the renderer's own test, IsGreatRiver).
	bool OnGreatRiver(const SrvFeed::UnitRecord& r) const
	{
		if(r.plot < 0 || static_cast<size_t>(r.plot) >= m_plots.size())
			return false;
		const SrvFeed::PlotRecord& p = m_plots[static_cast<size_t>(r.plot)];
		return p.feature >= 0 && srvrender::LiveTerrainFeatureType(p.feature) == kGreatRiverFeature;
	}

	Sp64Opt::Id m_id;
	float m_scale = 1.0f;
	std::string m_note;
	std::vector<SrvFeed::PlotRecord> m_plots;
	uint32_t m_plotGen = 0, m_plotW = 0, m_plotH = 0;
	uint32_t m_tableGen = 0;
	const std::map<int32_t, std::string>* m_unitTypes = nullptr;
	const std::map<std::string, float>* m_typeScale = nullptr;   // UnitType -> scale factor (percent / 100)
	const std::map<std::string, std::pair<float, float>>* m_typeSize = nullptr;   // UnitType -> (Length, Beam)
	std::map<std::string, float> m_autoScale;   // UnitType -> one-time auto scale
	const c5r::heightfield::HeightGrid* m_grid = nullptr;
	bool m_haveTypes = false;
	double m_now = 0;
	uint64_t m_frame = 0;
	std::map<int64_t, UnitState> m_states;
};

}  // namespace

std::unique_ptr<UnitExtra> MakeGreatRiverShipScale(Sp64Opt::Id id)
{
	return std::unique_ptr<UnitExtra>(new GreatRiverShipScale(id));
}

}  // namespace srvextras
