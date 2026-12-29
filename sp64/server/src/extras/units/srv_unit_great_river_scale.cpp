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
const float kYawRate = 12.0f;              // rad/s: a 180-degree reversal takes ~0.26 s, a bend is followed at once
const char* const kGreatRiverFeature = "FEATURE_SP_GREAT_RIVER";

// Nearest point on the main-river corridor (5B B: arc-length tracking). Each
// corridor station stores the smooth stem position/tangent and its arc length;
// a moving ship locks to one corridor path and advances its arc-length
// coordinate in a local window around the previous station, so it follows the
// river through bends instead of jumping between nearest points.
struct CorridorHit
{
	bool valid = false;
	int path = -1;
	float x = 0, y = 0, z = 0, yaw = 0, width = 0, dist = 0, along = 0;
};

// path < 0: all paths (acquisition). Otherwise only that path, restricted to
// the arc-length window [sMin, sMax] (tracking).
CorridorHit NearestCorridor(const c5r::heightfield::HeightGrid& g, float px, float py, int path = -1,
                            float sMin = -1e30f, float sMax = 1e30f)
{
	CorridorHit best;
	if(path >= 0 && static_cast<size_t>(path) >= g.riverCorridors.size())
		return best;
	const size_t first = path >= 0 ? static_cast<size_t>(path) : 0;
	const size_t last = path >= 0 ? first + 1 : g.riverCorridors.size();
	for(size_t pi = first; pi < last; ++pi)
	{
		const auto& pts = g.riverCorridors[pi];
		for(size_t i = 0; i + 1 < pts.size(); ++i)
		{
			const auto& a = pts[i];
			const auto& b = pts[i + 1];
			const float da = b.along - a.along;
			if(da <= 1e-6f)
				continue;
			// clip this segment to the arc-length window
			float t0 = (sMin - a.along) / da;
			float t1 = (sMax - a.along) / da;
			t0 = (std::max)(0.0f, t0);
			t1 = (std::min)(1.0f, t1);
			if(t0 > t1)
				continue;
			const float dx = b.x - a.x, dy = b.y - a.y;
			const float len2 = dx * dx + dy * dy;
			float t = len2 > 1e-12f ? ((px - a.x) * dx + (py - a.y) * dy) / len2 : 0.0f;
			t = (std::max)(t0, (std::min)(t1, t));
			const float qx = a.x + dx * t, qy = a.y + dy * t;
			const float d = std::hypot(px - qx, py - qy);
			if(!best.valid || d < best.dist)
			{
				best.valid = true;
				best.path = static_cast<int>(pi);
				best.x = qx;
				best.y = qy;
				best.z = a.z + (b.z - a.z) * t;
				best.yaw = a.yaw + std::remainder(b.yaw - a.yaw, 6.28318530717958647692f) * t;
				best.width = a.width + (b.width - a.width) * t;
				best.dist = d;
				best.along = a.along + da * t;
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
		// Track the stock root's motion: used for the direction at acquisition
		// (and to detect teleports / wrap jumps).
		float stepDist = 0.0f;
		const bool hadRoot = st.haveRoot;
		if(u.hasRoot)
		{
			if(hadRoot)
			{
				const float dx = u.rootX - st.lastRootX, dy = u.rootY - st.lastRootY;
				stepDist = std::hypot(dx, dy);
				if(stepDist > 0.1f && stepDist < 30.0f)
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
			st.corridorPath = -1;
			st.haveYaw = false;
		}
		// 5B B: for a walking ship, track an arc-length coordinate on one river
		// corridor path. The ship follows the smooth stem around bends (no
		// nearest-point jumps across the map or a loop). The blend fades out as
		// the root leaves the corridor, so entering/leaving the river does not
		// snap.
		bool nearRiver = false;
		float blend = 0.0f;
		CorridorHit hit;
		if(boat && alive && u.hasRoot && m_grid && !m_grid->riverCorridors.empty())
		{
			const bool reacquire = st.corridorPath < 0 || !hadRoot || stepDist >= 30.0f;
			if(reacquire)
			{
				hit = NearestCorridor(*m_grid, u.rootX, u.rootY);
				if(hit.valid)
				{
					const float half = hit.width * 0.5f;
					const float margin = onRiver ? 24.0f : 10.0f;
					if(hit.dist <= half + margin)
					{
						st.corridorPath = hit.path;
						st.corridorS = hit.along;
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
						st.corridorDir = 1.0f;
						if(haveDir)
						{
							const float bow = hit.yaw - 1.5707963267948966f;
							if(std::cos(std::atan2(dirY, dirX) - bow) < 0.0f)
								st.corridorDir = -1.0f;
						}
					}
				}
			}
			else
			{
				const float win = (std::max)(16.0f, 3.0f * stepDist + 8.0f);
				hit = NearestCorridor(*m_grid, u.rootX, u.rootY, st.corridorPath,
				                      st.corridorS - win, st.corridorS + win);
				if(hit.valid)
				{
					const float ds = hit.along - st.corridorS;
					if(std::fabs(ds) > 0.05f)
						st.corridorDir = ds > 0.0f ? 1.0f : -1.0f;
					st.corridorS = hit.along;
				}
			}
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
			if(blend <= 0.0f)
			{
				st.corridorPath = -1;
				st.haveYaw = false;
			}
		}
		if(blend > 0.0f)
		{
			io.root = true;
			io.rootX = u.rootX + (hit.x - u.rootX) * blend;
			io.rootY = u.rootY + (hit.y - u.rootY) * blend;
			io.rootZ = hit.z;
			io.riverWater = true;
			// The bow points along the corridor at the ship's arc length, in the
			// direction the arc length is moving (path order or reversed).
			const float corridorYaw = hit.yaw + (st.corridorDir < 0.0f ? 3.14159265358979323846f : 0.0f);
			const float stockYaw = cu::facingYaw(u.facing);
			const float delta = std::remainder(corridorYaw - stockYaw, 6.28318530717958647692f);
			const float targetYaw = stockYaw + delta * blend;
			if(!st.haveYaw)
			{
				st.haveYaw = true;
				st.yawCur = targetYaw;
				st.yawTarget = targetYaw;
				st.yawMs = m_now;
			}
			else
			{
				// Follow the tangent directly (no lag through bends); only a large
				// change (a reversal or a jump) is rate-limited so it turns smoothly.
				const float dt = (std::max)(0.0f, (std::min)(0.1f, static_cast<float>((m_now - st.yawMs) / 1000.0)));
				st.yawMs = m_now;
				st.yawTarget = targetYaw;
				const float diff = std::remainder(st.yawTarget - st.yawCur, 6.28318530717958647692f);
				const float maxStep = kYawRate * dt;
				if(std::fabs(diff) <= maxStep)
					st.yawCur = st.yawTarget;
				else
					st.yawCur += diff > 0.0f ? maxStep : -maxStep;
			}
			io.heading = true;
			io.yaw = st.yawCur;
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
			if(kv.second.haveYaw && kv.second.yawCur != kv.second.yawTarget)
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
		int corridorPath = -1;    // 5B B: locked corridor path (-1: none)
		float corridorS = 0;      // arc length along that path
		float corridorDir = 1;    // +1: path order, -1: against it
		bool haveYaw = false;     // a heading is being followed (moving ship)
		float yawCur = 0, yawTarget = 0;
		double yawMs = 0;         // frame clock of the last heading step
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
