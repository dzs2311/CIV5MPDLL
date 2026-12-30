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
const float kRootTau = 0.04f;              // stock-root position smoothing (s): absorbs the stepped position records
const float kBlendTime = 0.30f;            // entering/leaving the river: time-based blend (s)
const float kYawRate = 3.0f;               // rad/s: a 180-degree reversal takes ~1.05 s; normal bends are below it
const float kOmega = 100.0f * 0.017453292519943295f;   // turn-rate target in bends (rad/s)
const float kVMax = 240.0f;                // maximum arc-length catch-up speed (world units/s)
const float kVMin = 14.0f;                 // minimum speed through a bend
const float kAccel = 240.0f;               // arc-length acceleration (world units/s^2)
const float kLookAhead = 30.0f;            // curvature look-ahead (world units)
const float kLagSoft = 24.0f;              // lag allowed before catching up faster than the bend speed
const float kLagGain = 4.0f;               // catch-up speed per world unit of lag (1/s)
const float kAcquireMargin = 40.0f;        // root-to-corridor tolerance at acquisition (beyond the half width)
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

inline float clampf(float v, float lo, float hi) { return (std::max)(lo, (std::min)(hi, v)); }
inline float moveToward(float cur, float target, float maxDelta)
{
	const float d = target - cur;
	if(std::fabs(d) <= maxDelta)
		return target;
	return cur + (d > 0.0f ? maxDelta : -maxDelta);
}

struct CorridorPoint
{
	bool valid = false;
	float x = 0, y = 0, z = 0, yaw = 0, width = 0;
};

CorridorPoint CorridorPointAt(const c5r::heightfield::HeightGrid& g, int path, float s)
{
	CorridorPoint out;
	if(path < 0 || static_cast<size_t>(path) >= g.riverCorridors.size())
		return out;
	const auto& pts = g.riverCorridors[static_cast<size_t>(path)];
	if(pts.size() < 2)
		return out;
	if(s <= pts.front().along)
	{
		const auto& a = pts.front();
		out.valid = true; out.x = a.x; out.y = a.y; out.z = a.z; out.yaw = a.yaw; out.width = a.width;
		return out;
	}
	if(s >= pts.back().along)
	{
		const auto& a = pts.back();
		out.valid = true; out.x = a.x; out.y = a.y; out.z = a.z; out.yaw = a.yaw; out.width = a.width;
		return out;
	}
	size_t lo = 0, hi = pts.size() - 1;
	while(hi - lo > 1)
	{
		const size_t mid = (lo + hi) / 2;
		if(pts[mid].along <= s)
			lo = mid;
		else
			hi = mid;
	}
	const auto& a = pts[lo];
	const auto& b = pts[hi];
	const float da = b.along - a.along;
	const float t = da > 1e-9f ? (s - a.along) / da : 0.0f;
	out.valid = true;
	out.x = a.x + (b.x - a.x) * t;
	out.y = a.y + (b.y - a.y) * t;
	out.z = a.z + (b.z - a.z) * t;
	out.yaw = a.yaw + std::remainder(b.yaw - a.yaw, 6.28318530717958647692f) * t;
	out.width = a.width + (b.width - a.width) * t;
	return out;
}

float CorridorCurvatureAt(const c5r::heightfield::HeightGrid& g, int path, float s)
{
	const float d = 3.0f;
	const CorridorPoint a = CorridorPointAt(g, path, s - d);
	const CorridorPoint b = CorridorPointAt(g, path, s + d);
	if(!a.valid || !b.valid)
		return 0.0f;
	return std::fabs(std::remainder(b.yaw - a.yaw, 6.28318530717958647692f)) / (2.0f * d);
}

float CorridorLookaheadCurvature(const c5r::heightfield::HeightGrid& g, int path, float s, float dir, float look)
{
	if(path < 0 || static_cast<size_t>(path) >= g.riverCorridors.size())
		return 0.0f;
	const auto& pts = g.riverCorridors[static_cast<size_t>(path)];
	if(pts.size() < 2)
		return 0.0f;
	const float sLo = pts.front().along, sHi = pts.back().along;
	float k = 0.0f;
	for(float d = 0.0f; d <= look; d += 3.0f)
		k = (std::max)(k, CorridorCurvatureAt(g, path, clampf(s + dir * d, sLo, sHi)));
	return k;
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
		st.active = false;
		float target = 1.0f;
		const bool boat = r.domain == 0 /* DOMAIN_SEA */ || (r.flags & cu::kFlagEmbarked) != 0;
		const bool alive = (r.flags & (cu::kFlagDead | cu::kFlagDelayedDeath)) == 0;
		const bool onRiver = OnGreatRiver(r);
		const float dt = (st.lastMs >= 0.0 && m_now >= st.lastMs)
		                     ? clampf(static_cast<float>((m_now - st.lastMs) / 1000.0), 0.0f, 0.1f)
		                     : 0.0f;
		st.lastMs = m_now;

		// ---- stock root smoothing -------------------------------------------------
		// The EXE's position records arrive in steps (many frames hold the same root,
		// then a jump up to ~7 world units): follow the root with a short EMA so the
		// ship glides instead of jumping with each record.  A real teleport (or a new
		// move) snaps the filter.
		float stepDist = 0.0f;
		const bool hadRoot = st.haveRoot;
		if(u.hasRoot)
		{
			if(hadRoot)
			{
				const float dx = u.rootX - st.lastRootX, dy = u.rootY - st.lastRootY;
				stepDist = std::hypot(dx, dy);
				if(stepDist > 0.1f && stepDist < 40.0f)
				{
					st.moveX = dx;
					st.moveY = dy;
					st.haveMove = true;
				}
				// A root that was idle and starts moving: align the bow at the departure
				// instead of rate-limiting a 180-degree turnaround from the old dock yaw.
				if(st.idleMs > 0.12f && stepDist > 0.5f)
					st.alignYaw = true;
			}
			if(stepDist > 0.05f)
				st.idleMs = 0.0f;
			else
				st.idleMs += dt;
			if(!st.haveSmooth || !hadRoot || stepDist > 40.0f)
			{
				st.smoothX = u.rootX;
				st.smoothY = u.rootY;
				st.haveSmooth = true;
			}
			else
			{
				const float a = 1.0f - std::exp(-dt / kRootTau);
				st.smoothX += (u.rootX - st.smoothX) * a;
				st.smoothY += (u.rootY - st.smoothY) * a;
			}
			st.lastRootX = u.rootX;
			st.lastRootY = u.rootY;
			st.haveRoot = true;
		}
		else
		{
			// Dock / arrival: hand the ship back to the 5A anchor (or the stock placement).
			st.haveRoot = false;
			st.haveMove = false;
			st.haveSmooth = false;
			st.haveYaw = false;
			st.corridorPath = -1;
			st.haveTarget = false;
			st.blendCur = 0.0f;
			st.blendTarget = 0.0f;
			st.riverActive = false;
			st.idleMs = 0.0f;
			st.sSpeed = 0.0f;
			st.alignYaw = false;
			st.lost = false;
		}

		// ---- river projection: only on a Great River plot -----------------------
		// The previous model projected whenever the root was within half+margin of
		// the corridor, even on ordinary plots: at t=16.4 s of the real trace that
		// re-acquired at another arc length and turned the ship ~120 degrees.  Now a
		// ship is projected only while its plot is a Great River plot; entering or
		// leaving is blended over kBlendTime instead of by the root-to-stem distance.
		if(boat && alive && u.hasRoot)
		{
			if(onRiver)
			{
				st.riverActive = true;
				st.blendTarget = 1.0f;
			}
			else
				st.blendTarget = 0.0f;
		}
		else if(!u.hasRoot)
		{
			st.blendTarget = 0.0f;
		}
		if(st.blendCur < st.blendTarget)
			st.blendCur = (std::min)(st.blendTarget, st.blendCur + (kBlendTime > 1e-6f ? dt / kBlendTime : 1.0f));
		else if(st.blendCur > st.blendTarget)
			st.blendCur = (std::max)(st.blendTarget, st.blendCur - (kBlendTime > 1e-6f ? dt / kBlendTime : 1.0f));

		CorridorHit hit;
		CorridorPoint cp;
		bool haveCorridor = false;
		if(boat && alive && u.hasRoot && m_grid && !m_grid->riverCorridors.empty() && st.blendCur > 0.0f)
		{
			const bool needAcquire = onRiver && (st.corridorPath < 0 || !hadRoot || stepDist >= 40.0f || st.lost ||
			                                    st.blendCur <= 0.001f);
			if(needAcquire)
			{
				hit = NearestCorridor(*m_grid, u.rootX, u.rootY);
				if(hit.valid && hit.dist <= hit.width * 0.5f + kAcquireMargin)
				{
					st.corridorPath = hit.path;
					st.targetS = hit.along;
					st.corridorS = hit.along;
					st.sSpeed = 0.0f;
					st.haveTarget = true;
					st.lost = false;
					// Direction along the path from the root's motion, then facing.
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
						const float bowX = std::sin(hit.yaw), bowY = -std::cos(hit.yaw);
						if(bowX * dirX + bowY * dirY < 0.0f)
							st.corridorDir = -1.0f;
					}
					haveCorridor = true;
				}
			}
			else if(st.corridorPath >= 0)
			{
				const float win = (std::max)(24.0f, 3.0f * stepDist + 12.0f);
				hit = NearestCorridor(*m_grid, u.rootX, u.rootY, st.corridorPath,
				                      st.corridorS - win, st.corridorS + win);
				if(hit.valid)
				{
					st.targetS = hit.along;
					st.lost = false;
					haveCorridor = true;
				}
				else
					st.lost = true;
			}
			if(haveCorridor && st.corridorPath >= 0)
			{
				// Follow the target arc length with a curvature-limited speed: slow in
				// bends (turn rate <= kOmega), catch up on straights (<= kVMax), with an
				// acceleration limit.  The ship's arc length stays continuous even when
				// the root records step or the nearest corridor point jumps.
				const float ds = st.targetS - st.corridorS;
				const float lookDir = ds >= 0.0f ? 1.0f : -1.0f;
				const float kappa = CorridorLookaheadCurvature(*m_grid, st.corridorPath, st.corridorS, lookDir, kLookAhead);
				const float vTurn = kOmega / (std::max)(kappa, 1e-4f);
				// Allow a faster catch-up once the ship lags more than kLagSoft, so the
				// bend slowdown does not accumulate into a large delay; kYawRate still
				// caps the turn rate.
				const float lag = std::fabs(ds);
				const float vAllow = clampf((std::min)(kVMax, vTurn + kLagGain * (std::max)(0.0f, lag - kLagSoft)), kVMin, kVMax);
				const float want = clampf(dt > 1e-5f ? ds / dt : 0.0f, -vAllow, vAllow);
				st.sSpeed = moveToward(st.sSpeed, want, kAccel * dt);
				const float step = clampf(ds, -std::fabs(st.sSpeed) * dt, std::fabs(st.sSpeed) * dt);
				st.corridorS += step;
				if(std::fabs(ds) < 0.05f)
					st.corridorS = st.targetS;
				if(std::fabs(step) > 0.02f)
					st.corridorDir = step > 0.0f ? 1.0f : -1.0f;
				cp = CorridorPointAt(*m_grid, st.corridorPath, st.corridorS);
				if(!cp.valid)
				{
					st.corridorPath = -1;
					st.haveTarget = false;
					haveCorridor = false;
				}
			}
		}
		if(!onRiver && st.blendCur <= 0.0f)
		{
			st.corridorPath = -1;
			st.haveTarget = false;
		}

		// ---- output: blend smoothed stock root/yaw <-> corridor position/tangent --
		const float stockYaw = cu::facingYaw(u.facing);
		if(haveCorridor && cp.valid)
		{
			const float corridorYaw = cp.yaw + (st.corridorDir < 0.0f ? 3.14159265358979323846f : 0.0f);
			const float yawTarget = stockYaw + std::remainder(corridorYaw - stockYaw, 6.28318530717958647692f) * st.blendCur;
			if(st.blendCur > 0.0f && st.haveSmooth)
			{
				io.root = true;
				io.rootX = st.smoothX + (cp.x - st.smoothX) * st.blendCur;
				io.rootY = st.smoothY + (cp.y - st.smoothY) * st.blendCur;
				io.rootZ = cp.z;
				io.riverWater = true;
				st.active = true;
			}
			if(!st.haveYaw)
			{
				st.haveYaw = true;
				st.yawCur = yawTarget;
				st.yawTarget = yawTarget;
			}
			else if(st.alignYaw)
			{
				st.yawCur = yawTarget;
				st.yawTarget = yawTarget;
				st.alignYaw = false;
			}
			else
			{
				st.yawTarget = yawTarget;
				const float diff = std::remainder(st.yawTarget - st.yawCur, 6.28318530717958647692f);
				const float maxStep = kYawRate * dt;
				st.yawCur += clampf(diff, -maxStep, maxStep);
			}
			if(io.root)
			{
				io.heading = true;
				io.yaw = st.yawCur;
				st.active = true;
			}
		}
		else if(boat && alive && u.hasRoot && st.riverActive && st.haveSmooth)
		{
			// Off the river, but this ship was on the river during this move: keep
			// smoothing its stock root and stock facing (the root records still step).
			io.root = true;
			io.rootX = st.smoothX;
			io.rootY = st.smoothY;
			io.rootZ = 0.0f;
			io.riverWater = false;
			if(!st.haveYaw)
			{
				st.haveYaw = true;
				st.yawCur = stockYaw;
				st.yawTarget = stockYaw;
			}
			else if(st.alignYaw)
			{
				st.yawCur = stockYaw;
				st.yawTarget = stockYaw;
				st.alignYaw = false;
			}
			else
			{
				st.yawTarget = stockYaw;
				const float diff = std::remainder(st.yawTarget - st.yawCur, 6.28318530717958647692f);
				const float maxStep = kYawRate * dt;
				st.yawCur += clampf(diff, -maxStep, maxStep);
			}
			io.heading = true;
			io.yaw = st.yawCur;
			st.active = true;
		}

		if(boat && alive && (onRiver || st.blendCur > 0.0f || st.riverActive))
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
			const UnitState& s = kv.second;
			if(EvalAt(s, m_now) != s.target)
				return true;
			if(!s.active)
				continue;
			// The root smoothing, arc-length smoothing, blend and heading all keep
			// changing between position records: ask for the next frame so the ship
			// glides instead of holding a step.
			if(s.haveSmooth && std::hypot(s.smoothX - s.lastRootX, s.smoothY - s.lastRootY) > 0.03f)
				return true;
			if(s.haveTarget && std::fabs(s.targetS - s.corridorS) > 0.05f)
				return true;
			if(s.blendCur != s.blendTarget)
				return true;
			if(s.haveYaw && std::fabs(std::remainder(s.yawTarget - s.yawCur, 6.28318530717958647692f)) > 0.002f)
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
		bool haveSmooth = false;  // the smoothed root (follows the stepped position records)
		float smoothX = 0, smoothY = 0;
		double lastMs = -1.0;     // previous frame clock (dt for the filters)
		bool haveMove = false;    // a real movement vector was seen
		float moveX = 0, moveY = 0;
		float idleMs = 0;         // how long the root has been still (departure alignment)
		bool riverActive = false; // on the river (or was, during this move): smooth the root
		int corridorPath = -1;    // locked corridor path (-1: none)
		bool haveTarget = false;
		float targetS = 0;        // target arc length from the root projection
		float corridorS = 0;      // smoothed ship arc length
		float sSpeed = 0;         // signed arc-length speed (acceleration limited)
		float corridorDir = 1;    // +1: path order, -1: against it
		bool lost = false;        // the local corridor tracking failed this frame
		float blendCur = 0, blendTarget = 0;   // time-based stock<->corridor blend
		bool haveYaw = false;     // a heading is being followed (moving ship)
		float yawCur = 0, yawTarget = 0;
		bool alignYaw = false;    // a departure: start the heading at the target
		bool active = false;      // this frame overrode the root/yaw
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
