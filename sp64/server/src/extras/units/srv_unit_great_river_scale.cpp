// srv_unit_great_river_scale.cpp - GreatRiverShipScale (see the header).
#include "srv_unit_great_river_scale.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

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

const float kEaseMs = 300.0f;              // entering or leaving the river: ease over 0.3 s
const char* const kGreatRiverFeature = "FEATURE_SP_GREAT_RIVER";

// Nearest point on the main-river corridor. The corridor is the sampled
// centreline stored by BuildShipAnchors; a moving ship's stock root is
// projected onto it (5B A: no movement-timeline changes).
struct CorridorHit
{
	bool valid = false;
	float x = 0, y = 0, z = 0, yaw = 0, width = 0, dist = 0;
};

CorridorHit NearestCorridor(const c5r::heightfield::HeightGrid& g, float px, float py)
{
	CorridorHit best;
	for(const auto& path : g.riverCorridors)
	{
		for(size_t i = 0; i + 1 < path.size(); ++i)
		{
			const auto& a = path[i];
			const auto& b = path[i + 1];
			const float dx = b.x - a.x, dy = b.y - a.y;
			const float len2 = dx * dx + dy * dy;
			if(len2 < 1e-9f)
				continue;
			float t = ((px - a.x) * dx + (py - a.y) * dy) / len2;
			t = (std::max)(0.0f, (std::min)(1.0f, t));
			const float qx = a.x + dx * t, qy = a.y + dy * t;
			const float d = std::hypot(px - qx, py - qy);
			if(!best.valid || d < best.dist)
			{
				best.valid = true;
				best.x = qx;
				best.y = qy;
				best.z = a.z + (b.z - a.z) * t;
				// The corridor stores the smooth stem tangent at each station;
				// interpolate it instead of taking the segment direction (the
				// latter is noisy where the stations are close together).
				best.yaw = a.yaw + std::remainder(b.yaw - a.yaw, 6.28318530717958647692f) * t;
				best.width = a.width + (b.width - a.width) * t;
				best.dist = d;
			}
		}
	}
	return best;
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
		if(!u.rec || !m_haveTypes)
			return true;
		if(u.heldInFight)
			return true;   // the seam ignores every override of a unit held in a fight; its easing restarts after
		const SrvFeed::UnitRecord& r = *u.rec;
		UnitState& st = m_states[KeyOf(r.owner, r.id)];
		const bool firstSeen = st.seen == 0;
		st.seen = m_frame;
		float target = 1.0f;
		const bool boat = r.domain == 0 /* DOMAIN_SEA */ || (r.flags & cu::kFlagEmbarked) != 0;
		const bool alive = (r.flags & (cu::kFlagDead | cu::kFlagDelayedDeath)) == 0;
		const bool onRiver = OnGreatRiver(r);
		// Remember which way the ship actually travels: the corridor tangent is
		// stored in path order, but the bow must follow the direction of motion.
		// The stock root moves every frame while walking; keep the last real
		// movement vector (ignore noise and teleports / wrap jumps).
		if(u.hasRoot)
		{
			if(st.haveRoot)
			{
				const float dx = u.rootX - st.lastRootX, dy = u.rootY - st.lastRootY;
				const float d2 = dx * dx + dy * dy;
				if(d2 > 0.01f && d2 < 900.0f)
				{
					st.moveX = dx;
					st.moveY = dy;
					st.haveMove = true;
				}
			}
			st.lastRootX = u.rootX;
			st.lastRootY = u.rootY;
			st.haveRoot = true;
		}
		else
		{
			st.haveRoot = false;
			st.haveMove = false;
			st.haveYaw = false;
		}
		// 5B A: for a walking ship, project its stock root onto the river
		// corridor. The blend fades out as the root leaves the corridor, so
		// entering/leaving the river does not snap.
		bool nearRiver = false;
		float blend = 0.0f;
		CorridorHit hit;
		if(boat && alive && u.hasRoot && m_grid && !m_grid->riverCorridors.empty())
		{
			hit = NearestCorridor(*m_grid, u.rootX, u.rootY);
			if(hit.valid)
			{
				const float half = hit.width * 0.5f;
				const float margin = onRiver ? 24.0f : 10.0f;
				if(hit.dist <= half + margin)
				{
					const float t = (std::max)(0.0f, (std::min)(1.0f, (hit.dist - half) / margin));
					blend = 1.0f - t * t * (3.0f - 2.0f * t);
					nearRiver = blend > 0.0f;
				}
			}
		}
		if(blend > 0.0f)
		{
			io.root = true;
			io.rootX = u.rootX + (hit.x - u.rootX) * blend;
			io.rootY = u.rootY + (hit.y - u.rootY) * blend;
			io.rootZ = hit.z;
			io.riverWater = true;
			// Pick the corridor direction that agrees with the travel direction
			// (root motion first, then the stock facing). Without this the bow
			// always pointed in path order, i.e. the wrong way when sailing the
			// other direction.
			float corridorYaw = hit.yaw;
			float dirX = 0.0f, dirY = 0.0f;
			bool haveDir = false;
			if(st.haveMove)
			{
				dirX = st.moveX;
				dirY = st.moveY;
				haveDir = true;
			}
			else if(u.facing >= 0 && u.facing <= 5)
			{
				const float fy = cu::facingYaw(u.facing);
				dirX = std::cos(fy);
				dirY = std::sin(fy);
				haveDir = true;
			}
			if(haveDir)
			{
				const float bow = corridorYaw - 1.5707963267948966f;
				if(std::cos(std::atan2(dirY, dirX) - bow) < 0.0f)
					corridorYaw += 3.14159265358979323846f;
			}
			const float stockYaw = cu::facingYaw(u.facing);
			const float delta = std::remainder(corridorYaw - stockYaw, 6.28318530717958647692f);
			const float targetYaw = stockYaw + delta * blend;
			if(!st.haveYaw)
			{
				st.haveYaw = true;
				st.yawFrom = targetYaw;
				st.yawTo = targetYaw;
				st.yawSince = -1.0;
			}
			else if(std::fabs(std::remainder(targetYaw - st.yawTo, 6.28318530717958647692f)) > 1e-4f)
			{
				st.yawFrom = EvalYaw(st, m_now);
				st.yawTo = targetYaw;
				st.yawSince = m_now;
				if(std::fabs(std::remainder(st.yawTo - st.yawFrom, 6.28318530717958647692f)) < 1e-5f)
					st.yawSince = -1.0;
			}
			io.heading = true;
			io.yaw = EvalYaw(st, m_now);
		}
		if(boat && alive && (onRiver || nearRiver))
			target = ScaleFor(r, u);
		if(firstSeen)
		{
			// first sight: start at the target (a ship loaded on the river is already small, no fade in from full size)
			st.from = target;
			st.target = target;
			st.since = -1.0;
		}
		else if(target != st.target)
		{
			st.from = EvalAt(st, m_now);
			st.target = target;
			st.since = m_now;
			if(st.from == target)
				st.since = -1.0;
		}
		const float cur = EvalAt(st, m_now);
		if(cur < 0.9995f || cur > 1.0005f)   // shrink or enlarge; near full size no override is needed
		{
			io.scale = cur;
			m_c.scaled++;
		}
		return true;
	}

	bool animating() const override
	{
		for(const auto& kv : m_states)
		{
			if(EvalAt(kv.second, m_now) != kv.second.target)
				return true;
			if(kv.second.haveYaw && EvalYaw(kv.second, m_now) != kv.second.yawTo)
				return true;
		}
		return false;
	}

	struct Counts
	{
		uint64_t scaled = 0;
	};
	Counts m_c;

private:
	struct UnitState
	{
		uint64_t seen = 0;        // the extra's frame count when last offered (0: never)
		float from = 1.0f;        // the scale when the current ease began
		float target = 1.0f;      // the scale asked for now (m_scale on the river, 1 elsewhere)
		double since = -1.0;      // frame clock (ms) when the ease began; -1: at the target already
		bool haveRoot = false;    // the last frame carried a stock root
		float lastRootX = 0, lastRootY = 0;
		bool haveMove = false;    // a real movement vector was seen
		float moveX = 0, moveY = 0;
		bool haveYaw = false;     // the yaw ease (moving ship)
		float yawFrom = 0, yawTo = 0;
		double yawSince = -1.0;
	};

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

	static float EvalYaw(const UnitState& s, double now)
	{
		if(!s.haveYaw)
			return s.yawTo;
		if(s.yawSince < 0.0 || s.yawFrom == s.yawTo)
			return s.yawTo;
		double t = (now - s.yawSince) / (double)kEaseMs;
		if(!(t < 1.0))
			return s.yawTo;
		if(t < 0.0)
			t = 0.0;
		const float f = static_cast<float>(t * t * (3.0 - 2.0 * t));
		const float d = std::remainder(s.yawTo - s.yawFrom, 6.28318530717958647692f);
		return s.yawFrom + d * f;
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
					value = (std::min)(1.0f, 16.0f / o->second.second);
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
