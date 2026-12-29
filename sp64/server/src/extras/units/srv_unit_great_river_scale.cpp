// srv_unit_great_river_scale.cpp - GreatRiverShipScale (see the header).
#include "srv_unit_great_river_scale.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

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
		if(boat && alive && OnGreatRiver(r))
			target = ScaleFor(r);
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
			if(EvalAt(kv.second, m_now) != kv.second.target)
				return true;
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
	float ScaleFor(const SrvFeed::UnitRecord& r)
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
		// Auto size once per type from the model-derived hull beam: target beam
		// 16 world units, never enlarging. A manual SP64_GreatRiverShipScale
		// row above still wins; without a size row the option default is kept.
		if(m_unitTypes)
		{
			const auto t = m_unitTypes->find(r.unitType);
			if(t != m_unitTypes->end())
			{
				const auto cached = m_autoScale.find(t->second);
				if(cached != m_autoScale.end())
					return cached->second;
				float value = m_scale;
				if(m_typeSize && !m_typeSize->empty())
				{
					const auto o = m_typeSize->find(t->second);
					if(o != m_typeSize->end() && o->second.second > 0.0f)
						value = (std::min)(m_scale, 16.0f / o->second.second);
				}
				m_autoScale[t->second] = value;
				return value;
			}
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
