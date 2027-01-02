// srv_model_layer_c5r.cpp - the model module's layer on c5r::landmarks (epic 0561, ticket 4875): the model library
// (4872), the wire index, readTap, resolve and ModelRenderer (4873) behind srv_models_scene.h's ModelLayer seam. Written
// 2026-11-18 for this repository (GPL-3.0-or-later); research/05-graphics-composition/city-renderer.md 11.
//
// Written against 4873's declarations (c5r/landmarks/tap.h and draw.h at 450af292e on task-4873-draw-layer-harness, thread
// 0561 #6145) before they are merged: until the team branch carries those headers this file compiles to nothing, the
// factory stays empty and render_cities=1 / render_landmarks=1 take the D118 route ("this server build has no model
// layer"). The content checks of a tap frame live once, in readTap (lead2-0561 #6146).
//
// What the layer does:
//   open (worker): the install (with the active mods' folders) and the database copy -> ArtCatalogue, ModelLibrary,
//     WireIndex::build (every file's wire keys and texture identities), BuildingPrograms::open (the EXE's programs by
//     digest, D83).
//   setDevice: ModelRenderer::init (programs, states, samplers); null releases it.
//   prepare(budget): files made drawable one by one (ModelRenderer::prepare when 4873's renderer has it, thread 0561
//     #6160; without it every indexed file counts as drawable once the renderer is made, its buffers made at first draw).
//   drawableKeys: per drawable file every part's wire key, its file class, the model source(s) that use the file, and
//     whether the part is skinned (BuildIdentitySet decides the bits).
//   accept: readTap (all content checks) -> resolve -> the items kept for drawing (only the records the compositor
//     DROPPED or HELD (ticket 0788: dropped from the next frame on, the frame this tap is drawn in), unless drawAll).
//   draw: the pass's target (scene: the target with the largest area; reflection: the largest other one), the server's
//     frame textures (t7 fog mask, t8 cloud base; white / black without the server's fog), and since ticket 4882 the PS
//     inputs the EXE supplies itself, read from the install (c5r/landmarks/inputs.h: t5 the fog ramp, t6 the Buildings
//     ColorKey volume, t9 the TerrainFOW volume, t2-t4 the cubes by the tap's identity; 4875 left them unbound, which
//     drew every model black live, s3 point 8), and the frame's own camera rows in every drawn record's VS cb1
//     (rows 0-3 view-projection, 8-11 OverlayProj, 12 FOWAnim; city-renderer.md 11.11).
//   Ticket 0709 (pan-coherence.md 5.14): the scene pass also draws the instances the EXE culled at the drawn tap's camera
//     that an older drawn tap held and that are in the EXE's box at the frame's camera (CulledKeep, srv_models_scene.h),
//     each as its own record (its world rows, its tapped constants), at the frame's camera like the rest. The sightings
//     are taken from each tap the scene pass draws (once per tap), so a replay of the same frames in order keeps the same.
//   Ticket 0789 (D269, the model store; architect-2026-11-25-retained-world.md 6.1, 6.3): with KeepOptions::store the
//     keep has no age bound, holds its own copies (StoredInst: the record, four rows, constants pooled by content), runs
//     in the reflection pass too (its own store, its own cameras), removes only on R3's evidence, draws absent and
//     cut-tap instances (CulledKeep's rules (f), (g)), and accept() keeps the passed records of a key the compositor drops
//     at P (R5, drawsAtP). Skinned parts (material 6) are not in the store (their origin is not in their rows): R5 and
//     the module's skip of a cut tap cover them.
#if defined(__has_include)
#if __has_include("c5r/landmarks/tap.h") && __has_include("c5r/landmarks/draw.h")
#define SRV_MODELS_HAVE_C5R 1
#endif
#endif

#ifdef SRV_MODELS_HAVE_C5R
#include "srv_models_scene.h"
#include "srv_model_r5.h"   // ticket 0845
#include "srv_model_tap.h"
#include "c5r/landmarks/cpumesh.h"
#include "c5r/landmarks/draw.h"
#include "c5r/landmarks/river_guard.h"
#include "srv_guard_id.h"
#include "c5r/landmarks/inputs.h"
#include "c5r/landmarks/library.h"
#include "c5r/landmarks/tap.h"
#include "srv_aqueduct.h"
#include "../sunlit/state.h"
#include "srv_river_houses.h"
#include "srv_river_models.h"
#include "srv_river_model_table.h"
#include "srv_canal_layout.h"
#include "srv_reservoir.h"
#include "effects/srv_landmark_triggers.h"
#include "feed/srv_feed.h"
#include "c5r/cities/catalogue.h"
#include "c5r/gamefs/gamefiles.h"
#include "c5models/art.h"
#include "srv_options.h"
#include "extras/srv_extras.h"   // ticket 0808: RoadLayout's bridge placer (header only)

#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <unordered_set>
#include <type_traits>

namespace srvmodels {

namespace {

using namespace c5r::landmarks;
using srvrender::Qpc;
using srvrender::QpcToMs;
using srvrender::RNote;   // ticket 0652
using srvrender::RLog;    // ticket 0808

// 4873's renderer may have prepare(file) / prepared(file) (asked on thread 0561 #6160); detected, not assumed
template <class T, class = void>
struct HasPrepare : std::false_type {};
template <class T>
struct HasPrepare<T, decltype((void)std::declval<T&>().prepare(0u), void())> : std::true_type {};

template <class R>
c5r::Status PrepareFile(R& r, uint32_t file, std::true_type) { return r.prepare(file); }
template <class R>
c5r::Status PrepareFile(R&, uint32_t, std::false_type) { return c5r::Status::Ok(); }

KeyFamily FamilyOf(ModelClass c)
{
	return c == ModelClass::CityBlock ? KeyFamily::CityBlock : c == ModelClass::CityPiece ? KeyFamily::CityPiece : KeyFamily::Landmark;
}
KeySource SourceOf(Source s)
{
	switch(s)
	{
	case Source::Wonder: return KeySource::Wonder;
	case Source::Wall: return KeySource::Wall;
	case Source::GreatWall: return KeySource::GreatWall;
	case Source::CitySet: return KeySource::CitySet;
	default: return KeySource::LandmarkRow;
	}
}
VPModelKey Wire(const WireKey& k)
{
	VPModelKey w;
	memset(&w, 0, sizeof(w));
	w.ib = k.ib;
	w.vb = k.vb;
	w.t0 = k.t0;
	w.t1 = k.t1;
	w.startIndex = k.startIndex;
	w.indexCount = k.indexCount;
	w.baseVertex = k.baseVertex;
	w.flags = k.flags;
	return w;
}

// Ticket 0789 (was 0709's KeepRef, which pinned the whole tap scene it came from): a remembered instance as its OWN copy:
// its record (instRow / instanceCount unused), its four rows, its VS / PS cb1 contents by reference to a block shared by
// content (the layer's pool), a CPU-built record shared by the instances of one tapped draw.
struct ConstBlock
{
	TapConst c;                 // firstRow unused: the rows are below
	std::vector<Float4> rows;
};
struct StoredInst
{
	bool cpu = false;
	DrawItem item;
	std::shared_ptr<const CpuDrawItem> cpuItem;
	Float4 rows[4];
	std::shared_ptr<const ConstBlock> vs, ps;
};
typedef CulledKeep<StoredInst> Keep;
// Ticket 0789: one pass's store and the accepted tap's part of it
struct PassStore
{
	Keep keep;
	int target = -1;                       // the pass's target in the accepted tap (-1: none, or the store not active)
	std::vector<Keep::Seen> seen;          // the tap's drawn instances, committed at the pass's first draw of the tap
	std::unordered_set<uint64_t> held;     // every instance the tap holds on the target (any flag)
	bool pending = false, haveVp = false;
	float tapVp[16] = {};                  // the tap's main camera on the target
	ModelScene kept;                       // this frame's kept records
	TapCameraRows keptRows;
};

// Ticket 0789: a class's mode bit as the compositor gives it (shell/composite/unit_filter.cpp, the drop decision): blocks
// and single models VPMODE_CITIES, instanced landmarks VPMODE_LANDMARKS, a skinned part the one bit its set entry has
uint32_t PairBit(Material m)
{
	switch(m)
	{
	case Material::Blocks:
	case Material::Single: return VPMODE_CITIES;
	case Material::Instanced: return VPMODE_LANDMARKS;
	default: return 0;
	}
}
uint32_t DrawBit(const TapDraw& d)
{
	const uint32_t b = PairBit(d.material);
	return b ? b : (d.bits == VPMODE_CITIES || d.bits == VPMODE_LANDMARKS ? d.bits : 0u);
}

// Ticket 0709: the scene target (the largest) or the reflection's (the largest other one) of a scene
int TargetOf(const ModelScene& s, int pass)
{
	int best = -1, second = -1;
	uint64_t ba = 0, sa = 0;
	for(size_t i = 0; i < s.targets.size(); ++i)
	{
		const uint64_t a = (uint64_t)s.targets[i].width * s.targets[i].height;
		if(best < 0 || a > ba)
		{
			second = best;
			sa = ba;
			best = (int)i;
			ba = a;
		}
		else if(second < 0 || a > sa)
		{
			second = (int)i;
			sa = a;
		}
	}
	return pass == 0 ? best : second;
}

// Ticket 0709: an instance's identity: its part (the file and part, or a CPU-built draw's wire key), its material and the
// bits of its origin (row 3 x, y, z), as server/evidence/0709/holes.py matched the taps of 5.13
uint64_t KeepId(bool cpu, uint32_t file, uint32_t part, const WireKey* key, Material m, const Float4& origin)
{
	uint8_t b[96] = {};
	size_t n = 0;
	const auto put = [&](const void* p, size_t k) {
		memcpy(b + n, p, k);
		n += k;
	};
	const uint8_t tag = cpu ? 1 : 0, mat = (uint8_t)m;
	put(&tag, 1);
	put(&mat, 1);
	if(cpu && key)
	{
		put(&key->ib, 8);
		put(&key->vb, 8);
		put(&key->t0, 8);
		put(&key->t1, 8);
		put(&key->startIndex, 4);
		put(&key->indexCount, 4);
		put(&key->baseVertex, 4);
		put(&key->flags, 4);
	}
	else
	{
		put(&file, 4);
		put(&part, 4);
	}
	put(&origin.x, 4);
	put(&origin.y, 4);
	put(&origin.z, 4);
	return VPModelHash64(b, n);
}

bool KeepMaterial(Material m) { return m == Material::Single || m == Material::Instanced || m == Material::Blocks; }

// [Renderer] ServerGreatRiverFacilities: the old filename convention, a fallback only for a database without the
// SP_GreatRiverFacilities marker table (older Great River builds). New facilities are listed in that table.
static bool IsGreatRiverFacilityFileByPrefix(const ModelFile& mf)
{
	static const char kPrefix[] = "spgr_";
	if(mf.gr2.size() < sizeof(kPrefix) - 1)
		return false;
	for(size_t i = 0; i + 1 < sizeof(kPrefix); ++i)
	{
		char c = mf.gr2[i];
		if(c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
		if(c != kPrefix[i])
			return false;
	}
	return true;
}

// The compositor still discards the old, unaligned EXE shadow.
static const bool kGreatRiverFacilityServerShadow = true;

class C5rLayer : public ModelLayer
{
public:
	~C5rLayer() override
	{
		m_renderer.release();
		m_inputs.release();
	}

	c5r::Status open(const ModelsOptions& o, const std::wstring& dbPath) override
	{
		const int64_t q0 = Qpc();
		if(!c5m::SqliteTables::available())
			return c5r::Status::fail(c5r::Err::NotFound, "winsqlite3.dll is not available (the game database cannot be read)");
		c5m::Error e;
		if(!m_db.open(c5r::gamefs::toUtf8(dbPath), &e))
			return c5r::Status::fail(c5r::Err::Io, "the database copy '" + c5r::gamefs::toUtf8(dbPath) + "': " + e.what);
		m_renderer.normalMaps.load(m_db);
		ReadFacilityMarker();
		// Terrain needs these IDs before the worker opens the model library.
		auto improvementId = [&](bool enabled, const char* sql) {
			std::vector<c5m::DbRow> ids;
			if(enabled && m_db.query(sql,ids,&e) && ids.size()==1 && ids[0].size()==1 && !ids[0][0].null)
				return std::atoi(ids[0][0].text.c_str());
			return -1;
		};
		spguard::improvement().store(improvementId(o.greatriverFacilities && m_facilityFiles.count("spgr_guarda.gr2"),
            "SELECT CAST(ID AS TEXT) FROM Improvements WHERE Type='IMPROVEMENT_SPGR_GUARD'"));
        spdam::improvement().store(improvementId(o.greatriverFacilities && m_facilityFiles.count("spgr_dam0.gr2"),
		    "SELECT CAST(ID AS TEXT) FROM Improvements WHERE Type='IMPROVEMENT_SPGR_DAM'"));
		spcanal::improvement().store(improvementId(o.greatriverFacilities && m_facilityFiles.count("spgr_canalastraight.gr2"),
		    "SELECT CAST(ID AS TEXT) FROM Improvements WHERE Type='IMPROVEMENT_SPGR_CANAL'"));
		RNote("models: early river IDs canal=%d dam=%d", spcanal::improvement().load(), spdam::improvement().load());
		c5r::gamefs::GameFiles::Options fo;
		fo.extraLooseRoots = o.looseRoots;
		C5R_TRY(m_files.open(o.install, fo));
		C5R_TRY(m_art.load(m_files, m_db));
		std::vector<std::string> ports;
		std::array<std::string,4> docks{}, boats{}, shore{};
        std::array<std::string,3> fishFiles{}, crops{};
        std::array<std::string,14> damFiles{};
        std::array<std::string,22> pieces{};
        std::vector<std::string> aqNames;
        std::map<std::string,std::string> fortAliases;
        const bool ferry=o.greatriverFacilities && m_facilityFiles.count("spgr_ferry.gr2");
		std::vector<c5m::DbRow> fishRows;
		const bool fishing=ferry && m_db.query("SELECT ID FROM Improvements WHERE Type='IMPROVEMENT_SPGR_FISHING'",fishRows,&e) && !fishRows.empty();
		const bool dams=o.greatriverFacilities && m_facilityFiles.count("spgr_dam0.gr2");
        const bool aqueduct=o.greatriverFacilities && m_facilityFiles.count("spgr_aqwheel.gr2")
            && m_facilityFiles.count("spgr_aqstraight.gr2");
        m_wheelId=improvementId(aqueduct,"SELECT CAST(ID AS TEXT) FROM Improvements WHERE Type='IMPROVEMENT_SPGR_WHEEL'");
        m_aqId=improvementId(aqueduct,"SELECT CAST(ID AS TEXT) FROM Improvements WHERE Type='IMPROVEMENT_SPGR_AQUEDUCT'");
        const bool canal=o.greatriverFacilities && m_facilityFiles.count("spgr_canalastraight.gr2");

        m_riverModels=RiverModelRegistry{};
        RiverModelTable table;
        std::vector<c5m::DbRow> modelRows;
        const bool configured=o.greatriverFacilities && m_facilityMarker &&
            m_db.rows("SP_GreatRiverModels",{"FacilityType","Slot","Model","Variant","Era","State",
                      "Anchor","Shared","Preload","CastShadow"},modelRows,&e) &&
            table.load(modelRows,m_facilityFiles);
        if(configured) {
            auto assign=[&](const char* role,auto& names) {
                for(size_t i=0;i<names.size();++i) names[i]=table.file(role,int(i));
            };
            assign("dock",docks);
            assign("boat",boats);
            assign("shore",shore);
            assign("fish",fishFiles);
            assign("crop",crops);
            assign("dam",damFiles);
            assign("canal",pieces);
            if(m_wheelId>=0 && m_aqId>=0) {
                aqNames.resize(m_aq.size());
                assign("aqueduct",aqNames);
            }
            for(const auto& group:table.groups) {
                const auto& role=group.first;
                if((role=="fish" && !fishing) || (role=="dam" && !dams) ||
                   (role=="canal" && !canal) ||
                   ((role=="aqueduct" || role=="crop") && aqNames.empty())) continue;
                for(const auto& slot:group.second) {
                    const auto& entry=slot.second;
                    if(!entry.preload) continue;
                    if(entry.shared) {
                        ports.push_back(entry.name);
                        continue;
                    }
                    if(role=="guard" && !entry.anchor)
                        fortAliases.emplace(table.guardKey(entry),entry.name);
                    // Crossings and base guards are already supplied by ArtDefine_Landmarks.
                    if(role=="crossing" || (role=="guard" && entry.anchor)) continue;
                    m_riverModels.add(entry.name,role.c_str(),ports,entry.anchor);
                }
            }
            RNote("SPGR model table: %u rows, %u guard layouts",unsigned(modelRows.size()),unsigned(fortAliases.size()));
        } else if(o.greatriverFacilities) {
            RNote("SPGR model table absent or invalid, using legacy catalogue");
            docks={"harbor_anc.gr2","harbor_mid.gr2","harbor_ind.gr2","harbor_mod.gr2"};
            ports.insert(ports.end(),docks.begin(),docks.end());
            boats={{"workboat.gr2","cargo_ship_early.gr2","workboat_industrial.gr2","transport.gr2"}};
            shore={"rennlighthouse.gr2","indlighthouse.gr2","med_trading_post1.gr2","mod_trading_post1.gr2"};
            fishFiles={{"fish.gr2","fish_industrial.gr2","crab.gr2"}};
            damFiles={"spgr_dam0.gr2","spgr_dam0ruin.gr2","spgr_dam1.gr2","spgr_dam1ruin.gr2",
            "spgr_dam2.gr2","spgr_dam2ruin.gr2","spgr_dam3.gr2","spgr_dam3ruin.gr2",
            "spgr_damscaf0.gr2","spgr_damscaf1.gr2","spgr_damflow0.gr2","spgr_damflow1.gr2",
            "spgr_damfoam0.gr2","spgr_damfoam1.gr2"};
            pieces={"spgr_canalastraight.gr2","spgr_canalabent.gr2","spgr_canalaend.gr2",
							  "spgr_canalistraight.gr2","spgr_canalibent.gr2","spgr_canaliend.gr2",
			"spgr_canalworkastraight.gr2",
			"spgr_canalworkabent.gr2",
			"spgr_canalworkaend.gr2",
			"spgr_canalworkistraight.gr2",
			"spgr_canalworkibent.gr2",
			"spgr_canalworkiend.gr2",
			"spgr_canalruinastraight.gr2",
			"spgr_canalruinabent.gr2",
			"spgr_canalruinaend.gr2",
			"spgr_canalruinistraight.gr2",
			"spgr_canalruinibent.gr2",
			"spgr_canalruiniend.gr2",
			"spgr_canalscafastraight.gr2",
			"spgr_canalscafabent.gr2",
			"spgr_canalscafistraight.gr2",
			"spgr_canalscafibent.gr2"};

            ports.insert(ports.end(),boats.begin(),boats.end());
            ports.insert(ports.end(),shore.begin(),shore.end());
            if(fishing) ports.insert(ports.end(),fishFiles.begin(),fishFiles.end());
            for(const auto& name:m_facilityFiles) {
                if(!guard::model(name)) continue;
                for(const char* kind:{"bend","sharp","fork","mouth"}) {
                    const auto file=guard::variant(name,kind);
                    fortAliases.emplace(file,file);
                }
            }
            for(const auto& alias:fortAliases) m_riverModels.add(alias.second,"guard",ports);
            if(dams) for(size_t i=0;i<m_dam.size();++i)
                m_riverModels.add(damFiles[i],"dam",ports,i<2 || i==8);
            if(m_wheelId>=0 && m_aqId>=0) {
                for(auto kind:{"wheel","straight","turn60","turn120","divider","basin","spur"})
                    for(auto suffix:{"","work","ruin","water"})
                        aqNames.push_back(std::string("spgr_aq")+kind+suffix+".gr2");
                aqNames.emplace_back("spgr_aqwheelrotor.gr2");
                for(int i=0;i<3;++i) {
                    crops[i]=spaq::cropName(i);
                    ports.push_back(crops[i]);
                }
                for(const auto& name:aqNames)
                    m_riverModels.add(name,"aqueduct",ports,m_facilityFiles.count(name)!=0);
            }
            if(canal) for(size_t i=0;i<m_canal.size();++i)
                m_riverModels.add(pieces[i],"canal",ports,i==0);
        }
        const bool scoped = o.greatriverFacilities && !o.cities && !o.landmarks && m_facilityMarker && !m_facilityFiles.empty();
		std::unordered_set<std::string> selected;
		if(scoped) {
			selected = m_facilityFiles;
			selected.insert(ports.begin(),ports.end());
			for(const auto& cs : m_art.citySets())
				if(cs.culture<6 && cs.eraSlot<4) selected.insert(c5m::basename_lower(cs.granny));
		}
		C5R_TRY(m_lib.load(m_files, m_db, m_art, ports, scoped ? &selected : nullptr));
		m_index.reset(new WireIndex(m_lib, m_files));
		C5R_TRY(m_index->build());
		addCpuTextureNames(*m_index);   // ticket 4879: the bridge's maps (no library file names them)
		C5R_TRY(m_programs.open(o.exe));
		if(o.greatriverFacilities && kGreatRiverFacilityServerShadow)
		{
			const c5r::Status ms = m_programs.openMask(o.exe);
			if(ms.ok())
				RNote("models: Great River facility shadow mask: material 4 pass 1 programs loaded (VS 88c2b7d4 + PS e12e9eaf)");
			else
				RNote("LOUD: models: the Great River facility shadow mask programs are unavailable (%s); the facilities keep their "
				      "colour pass and cast no server shadow", ms.str().c_str());
		}
		else if(o.greatriverFacilities)
			RNote("models: Great River facility server shadows are OFF (temporary): the bridge keeps its placement on the river "
			      "section and the EXE's old bridge shadow mask stays dropped");
		// ticket 4882: the PS inputs the EXE supplies itself (t2-t6, t9), from the same install
		C5R_TRY(m_inputs.open(m_files));
		// the sources that use each file (a skinned part's bit comes from it)
		m_fileSources.assign(m_lib.files().size(), std::set<KeySource>());
		for(const Model& m : m_lib.models())
			if(m.file >= 0 && (size_t)m.file < m_fileSources.size())
				m_fileSources[(size_t)m.file].insert(SourceOf(m.source));
		m_prepared.assign(m_lib.files().size(), false);
		// [Renderer] ServerGreatRiverFacilities owns the SPGR_* models. With ServerLandmarks = 0 only they are taken
		// over; with ServerLandmarks = 1 every other landmark is taken over as well, while the SPGR_* files still
		// follow ServerGreatRiverFacilities alone (off: they stay with the EXE).
		m_facilitiesOnly = o.greatriverFacilities && !o.landmarks;
		m_citiesEnabled = o.cities;
		m_houses = riverhouses::Houses();
        m_riverModels.resolve(m_lib,m_facilityFiles,[](const char* category,const char* name){
            RNote("SPGR %s: missing, invalid or multipart model %s",category,name);
        });
        m_shadowFiles=m_facilityFiles;
        if(configured) for(const auto& group:table.groups) for(const auto& slot:group.second)
            if(!slot.second.shadow) m_shadowFiles.erase(slot.second.name);
        m_aq.fill(-1);
        for(int i=0;i<3;i++){
            const int fi=aqNames.empty()?-1:m_lib.fileIndex(crops[i],1.f);
            m_crop[i]=fi;
            if(fi>=0) m_houses.resources.insert(fi);
            RNote("SPGR crop %d file=%d parts=%u",i,fi,fi<0?0u:unsigned(m_lib.files()[fi].layout.parts.size()));
        }
        for(size_t i=0;i<aqNames.size();++i) {
            m_aq[i]=m_riverModels.index(aqNames[i]);
            if(m_aq[i]<0) { m_aq.fill(-1); break; }
        }
        spaq::wheelPlot().store(m_aq[0]>=0?m_wheelId:-1);
        spaq::canalPlot().store(m_aq[0]>=0?m_aqId:-1);
        m_forts.clear();
        for(const auto& alias:fortAliases) {
            const int f=m_riverModels.index(alias.second);
            if(f>=0) m_forts.emplace(alias.first,f);
        }
        m_dam.fill(-1);
        if(dams) for(size_t i=0;i<m_dam.size();++i)
            m_dam[i]=m_riverModels.index(damFiles[i]);
        m_canal.fill(-1);
        if(canal) {
            bool ok=true;
            for(size_t i=0;i<m_canal.size();++i) {
                m_canal[i]=m_riverModels.index(pieces[i]);
                if(i<6 && m_canal[i]<0) ok=false;
            }
			if(!ok) spcanal::improvement().store(-1);
			RNote("models: SPGR canal improvement %d",spcanal::improvement().load());
		}
		if(o.greatriverFacilities)
		{
			for(const auto& cs : m_art.citySets())
			{
				if(cs.culture>=6 || cs.eraSlot>=4) continue;
				const int fi=m_lib.fileIndex(cs.granny,1.f);
				const FileBuffers* buffers=nullptr;
				riverhouses::Set buildings;
				if(fi>=0 && m_lib.resident(fi,&buffers).ok() && buffers &&
				   buildings.select(fi,m_lib.files()[fi],*buffers))
				{
					m_houses.styles[{(int)cs.culture,(int)cs.eraSlot}]=std::move(buildings);
					m_houses.resources.insert(fi);
				}
			}
			for(size_t slot=0; slot<m_houses.docks.size(); ++slot)
			{
				const int fi=m_lib.fileIndex(docks[slot],1.f);
				if(fi>=0) m_houses.selectDock(slot,fi,m_lib.files()[fi]);
				{
					const int bi=m_lib.fileIndex(boats[slot],1.f);
					if(bi>=0) m_houses.selectBoat(slot,bi,m_lib.files()[bi]);
				}
			}
			for(int slot=0;slot<4;++slot)
			{
				const int fi=m_lib.fileIndex(shore[slot],1.f);
				const FileBuffers* buffers=nullptr;
				if(fi>=0 && m_lib.resident(fi,&buffers).ok() && buffers)
					m_houses.selectShore(slot,fi,m_lib.files()[fi],*buffers);
				RNote("models: Great River shore %s parts=%u",shore[slot].c_str(),(unsigned)m_houses.shore[slot].parts.size());
			}
			if(ferry) RNote("models: Great River ferry boats=%d/%d/%d/%d",
				m_houses.boats[0],m_houses.boats[1],m_houses.boats[2],m_houses.boats[3]);
			if(fishing)
			{
				for(const auto& name:fishFiles)
				{
					const int fi=m_lib.fileIndex(name,1.f);
					if(fi>=0) m_houses.selectFishing(fi,m_lib.files()[fi]);
				}
				RNote("models: fishing fleet loaded=%d skiff=%d motor=%d net=%d",m_houses.loaded.file,
				      m_houses.skiff.file,m_houses.motor.file,m_houses.net.file);
			}
			m_riverCulture.clear();
			m_riverEra.clear();
			std::vector<c5m::DbRow> rows;
			const char* types[]={"ARTSTYLE_SOUTH_AMERICA","ARTSTYLE_ASIAN","ARTSTYLE_MIDDLE_EAST",
			                     "ARTSTYLE_EUROPEAN","ARTSTYLE_GRECO_ROMAN","ARTSTYLE_POLYNESIAN"};
			if(m_db.rows("ArtStyleTypes",{"ID","Type"},rows,&e))
				for(const auto& row:rows)
					for(int i=0;i<6;++i)
						if(row.size()==2 && row[1].text==types[i]) m_riverCulture[std::atoi(row[0].text.c_str())]=i;
			rows.clear();
			if(m_db.rows("Eras",{"ID","Type"},rows,&e))
				for(const auto& row:rows)
					if(row.size()==2) m_riverEra[std::atoi(row[0].text.c_str())]=(std::max)(0,m_art.eraSlot(row[1].text));
			RNote("models: Great River bridge houses: %u sets, ports=%d/%d/%d/%d cities=%d", (unsigned)m_houses.styles.size(),
			      m_houses.docks[0],m_houses.docks[1],m_houses.docks[2],m_houses.docks[3],o.cities ? 1 : 0);
		}
		m_greatriverFacilities = o.greatriverFacilities;
        for(int f:m_houses.resources) m_riverModels.scenery(f);
        loadLandmarkFx();
		m_landmarksOnly = o.landmarks && !o.greatriverFacilities;
		RNote("models: scope: cities=%d landmarks=%d greatriver_facilities=%d; Great River facilities are %s (marker %s); "
		      "other landmarks are %s",
		      o.cities ? 1 : 0, o.landmarks ? 1 : 0, o.greatriverFacilities ? 1 : 0,
		      m_greatriverFacilities ? "server-drawn by ID47" : "left with the EXE",
		      m_facilityMarker ? "table SP_GreatRiverFacilities" : "legacy SPGR_* prefix",
		      o.landmarks ? "server-drawn" : "left with the EXE");
		{
			// ticket 0845: DIAGNOSTIC only (no config or options key): "1" restores R5's old rule for CPU-built records
			char v[8] = {};
			const DWORD n = GetEnvironmentVariableA("C5_RENDER_MODELS_R5_CPU_PASSED", v, (DWORD)sizeof(v));
			m_r5CpuOldRule = n > 0 && n < sizeof(v) && strcmp(v, "1") == 0;
			if(m_r5CpuOldRule)
				RNote("LOUD: models: C5_RENDER_MODELS_R5_CPU_PASSED=1 - DIAGNOSTIC: R5 draws a CPU-built record the compositor "
				      "passed although its key was in the set (ticket 0845's double comes back)");
		}
		m_openMs = QpcToMs(Qpc() - q0);
		return c5r::Status::Ok();
	}
	c5r::Status setDevice(ID3D11Device* dev) override
	{
		m_renderer.release();   // also the programs' device objects
		m_inputs.release();
		m_prepared.assign(m_lib.files().size(), false);
		m_next = 0;
		m_deviceOk = false;
		if(!dev)
			return c5r::Status::Ok();

		C5R_TRY(m_renderer.init(dev, m_programs, m_lib, m_files,
		                        static_cast<uint32_t>(SrvOptions().ModelAnisotropy())));
		m_renderer.setCpuMeshes(&m_cpu);   // ticket 4879
		C5R_TRY(m_inputs.create(dev));   // ticket 4882
		m_deviceOk = true;
		return c5r::Status::Ok();
	}
	// [Renderer] ServerGreatRiverFacilities: which GR2s are the Great River facilities. The marker table
	// (SP_GreatRiverFacilities.Model, one GR2 base name per row) is authoritative when present; only a database without
	// that table falls back to the legacy SPGR_* prefix. An existing but empty table marks no facility.
	bool IsFacilityFile(const ModelFile& mf) const
	{
		return m_facilityMarker ? m_facilityFiles.count(mf.gr2) != 0 : IsGreatRiverFacilityFileByPrefix(mf);
	}
	void ReadFacilityMarker()
	{
		m_facilityFiles.clear();
		m_facilityMarker = false;
		std::vector<c5m::DbRow> found;
		c5m::Error e;
		const bool hasTable = m_db.query("SELECT 1 FROM sqlite_master WHERE type='table' AND name='SP_GreatRiverFacilities'", found, &e) &&
		                      !found.empty();
		if(!hasTable)
		{
			RNote("models: Great River facility marker table SP_GreatRiverFacilities is absent; using the legacy SPGR_* filename convention");
			return;
		}
		std::vector<c5m::DbRow> rows;
		c5m::Error re;
		if(!m_db.rows("SP_GreatRiverFacilities", {"Model"}, rows, &re))
		{
			RNote("LOUD: models: the SP_GreatRiverFacilities marker table cannot be read (%s); using the legacy SPGR_* filename convention",
			      re.what.c_str());
			return;
		}
		m_facilityMarker = true;
		for(const c5m::DbRow& row : rows)
		{
			if(row.empty() || row[0].null)
				continue;
			const std::string name = c5m::basename_lower(row[0].text);
			if(!name.empty())
				m_facilityFiles.insert(name);
		}
		RNote("models: Great River facility marker: %u GR2 name(s) from SP_GreatRiverFacilities", (unsigned)m_facilityFiles.size());
	}
	bool inScope(const ModelFile& mf) const
	{
		if(mf.cls == ModelClass::Unknown) return false;
		return !m_facilitiesOnly || IsFacilityFile(mf) ||
		       (m_citiesEnabled && (mf.cls == ModelClass::CityBlock || mf.cls == ModelClass::CityPiece));
	}
	bool prepare(double budgetMs) override
	{
		if(!m_deviceOk || m_next >= m_prepared.size())
			return false;
		const int64_t q0 = Qpc();
		bool changed = false;
		while(m_next < m_prepared.size())
		{
			const uint32_t f = (uint32_t)m_next++;
			if(!m_lib.files()[f].ok)
				continue;
			if(!inScope(m_lib.files()[f]) && !m_riverModels.needsBuffers(int(f)))
                continue;
			// [Renderer] ServerGreatRiverFacilities: the facility switch owns the SPGR_* files. With ServerLandmarks = 1
			// and ServerGreatRiverFacilities = 0 the full landmark layer takes every other landmark and leaves the
			// Great River facilities with the EXE, so the facility switch alone decides who draws them.
			if(m_landmarksOnly && IsFacilityFile(m_lib.files()[f]))
				continue;
			const c5r::Status st = PrepareFile(m_renderer, f, HasPrepare<ModelRenderer>());
			if(st.ok())
			{
				m_prepared[f] = true;
				changed = true;
			}
			else {
                ++m_prepareFailed;
                if(m_riverModels.needsBuffers(int(f)))
                    RNote("SPGR GPU prepare failed: %s: %s",m_lib.files()[f].gr2.c_str(),st.str().c_str());
            }
			if(QpcToMs(Qpc() - q0) >= budgetMs)
				break;
		}
        if(m_next==m_prepared.size() && !m_forts.empty()) {
            size_t ready=0;
            for(const auto& fort:m_forts) if(m_prepared[fort.second]) ++ready;
            RNote("SPGR guard: GPU ready %u/%u registered layouts",unsigned(ready),unsigned(m_forts.size()));
        }
		return changed;
	}
	void drawableKeys(std::vector<KeyInfo>& out) const override
	{
		out.clear();
		for(uint32_t f = 0; f < m_prepared.size(); ++f)
		{
			if(!m_prepared[f])
				continue;
			if(!inScope(m_lib.files()[f]))
				continue;
			if(m_landmarksOnly && IsFacilityFile(m_lib.files()[f]))
				continue;
			const ModelFile& mf = m_lib.files()[f];
			for(uint32_t p = 0; p < mf.layout.parts.size(); ++p)
			{
				const WireKey* k = m_index->key(f, p);
				if(!k)
					continue;
			KeyInfo ki;
			ki.key = Wire(*k);
			ki.family = FamilyOf(mf.cls);
			ki.skinned = mf.layout.parts[p].skinned;
			ki.facility = m_greatriverFacilities && IsFacilityFile(mf);
				// one entry per source using the file: a skinned part used by a city source and a landmark row becomes a
				// conflict in BuildIdentitySet and stays with the EXE
				const std::set<KeySource>& src = m_fileSources[f];
				if(src.empty())
				{
					ki.source = KeySource::LandmarkRow;
					out.push_back(ki);
				}
				for(KeySource s : src)
				{
					ki.source = s;
					out.push_back(ki);
					if(!ki.skinned)
						break;   // a rigid part's bit comes from its file's class: one entry
				}
			}
		}
		// ticket 4879: the CPU-built meshes whose buffers are held and whose textures are drawable
		if(m_facilitiesOnly && !m_citiesEnabled)
			return;
		for(const auto& kv : m_cpuKeys)
		{
			KeyInfo ki;
			ki.key = Wire(kv.first);
			ki.family = kv.second == Material::Blocks ? KeyFamily::CityBlock : KeyFamily::CityPiece;
			ki.source = KeySource::CpuCopied;
			ki.skinned = false;
			out.push_back(ki);
		}
	}
	// ---- ticket 4879: the CPU-built meshes (cpumesh.h, srv_model_geom.h) ----
	c5r::Status addGeometry(uint32_t kind, uint64_t hash, uint32_t stride, const uint8_t* p, size_t n) override
	{
		return m_cpu.add(kind == VPMGEOM_KIND_INDEX32 ? GeomKind::Index32 : GeomKind::Vertex, hash, stride, p, n);
	}
	bool holdsGeometry(uint32_t kind, uint64_t hash) const override
	{
		return m_cpu.has(kind == VPMGEOM_KIND_INDEX32 ? GeomKind::Index32 : GeomKind::Vertex, hash);
	}
	void releaseGeometry(uint32_t kind, uint64_t hash) override
	{
		const bool ib = kind == VPMGEOM_KIND_INDEX32;
		if(!m_cpu.remove(ib ? GeomKind::Index32 : GeomKind::Vertex, hash))
			return;
		for(auto it = m_cpuKeys.begin(); it != m_cpuKeys.end();)
		{
			if((ib ? it->first.ib : it->first.vb) == hash)
			{
				it = m_cpuKeys.erase(it);
				m_cpuChanged = true;
			}
			else
				++it;
		}
	}
	void heldGeometry(std::vector<std::pair<uint32_t, uint64_t>>& out) const override
	{
		out.clear();
		for(const auto& k : m_cpu.list())
			out.emplace_back(k.first == GeomKind::Index32 ? VPMGEOM_KIND_INDEX32 : VPMGEOM_KIND_VERTEX, k.second);
	}
	bool geometryBytes(uint32_t kind, uint64_t hash, uint32_t* stride, std::vector<uint8_t>* bytes) const override
	{
		// ticket 4888: the scene bundle's model_geom member (the bytes as the store holds them, checked by hash on entry)
		const CpuBuffer* b = m_cpu.get(kind == VPMGEOM_KIND_INDEX32 ? GeomKind::Index32 : GeomKind::Vertex, hash);
		if(!b)
			return false;
		if(stride)
			*stride = b->stride;
		if(bytes)
			*bytes = b->bytes;
		return true;
	}
	bool takeCpuKeysChanged() override
	{
		const bool c = m_cpuChanged;
		m_cpuChanged = false;
		return c;
	}
	std::string geometryLine() const override
	{
		char b[256];
		_snprintf_s(b, sizeof(b), _TRUNCATE, " cpu held=%u kb=%llu keys=%u r32=%u resolved=%u nogeom=%u stride=%u unnamed=%u notex=%u",
		            (uint32_t)m_cpu.size(), (unsigned long long)(m_cpu.bytes() / 1024), (uint32_t)m_cpuKeys.size(), m_cpuRep.r32,
		            m_cpuRep.resolved, m_cpuRep.noGeometry, m_cpuRep.badStride, m_cpuRep.textureUnnamed, m_cpuNoTex);
		std::string out = b;
		// ticket 0791 (after nogeom=, which log readers parse as it is): taps with any nogeom draw (passed ones included:
		// the EXE draws those), and the hole: taps and records the compositor DROPPED or HELD whose buffers are not held
		_snprintf_s(b, sizeof(b), _TRUNCATE, " nogeom_frames=%llu nogeom_dropped_frames=%llu nogeom_dropped=%llu",
		            (unsigned long long)m_noGeomTaps, (unsigned long long)m_noGeomDroppedTaps, (unsigned long long)m_noGeomDropped);
		out += b;
		if(m_badRange || m_badStride || m_badEmpty)   // ticket 5857: only once a draw did not fit (all taps)
		{
			_snprintf_s(b, sizeof(b), _TRUNCATE, " bad range=%llu stride=%llu empty=%llu", (unsigned long long)m_badRange,
			            (unsigned long long)m_badStride, (unsigned long long)m_badEmpty);
			out += b;
		}
		if(m_r5Cpu.skipped || m_r5Cpu.drawn || m_r5Cpu.holes)   // ticket 0845: only once R5 met such a record
		{
			_snprintf_s(b, sizeof(b), _TRUNCATE, " r5cpu skipped=%llu frames=%llu drawn=%llu holes=%llu",
			            (unsigned long long)m_r5Cpu.skipped, (unsigned long long)m_r5Cpu.skipFrames,
			            (unsigned long long)m_r5Cpu.drawn, (unsigned long long)m_r5Cpu.holes);
			out += b;
		}
		if(m_bridgeT.seen)   // ticket 0808: only once RoadLayout's placer met a bridge
		{
			_snprintf_s(b, sizeof(b), _TRUNCATE,
			            " bridges seen=%llu moved=%llu dropped=%llu kept=%llu dup=%llu fitfail=%llu nobuf=%llu max_shift=%.1f max_turn=%.1f",
			            (unsigned long long)m_bridgeT.seen, (unsigned long long)m_bridgeT.moved, (unsigned long long)m_bridgeT.dropped,
			            (unsigned long long)m_bridgeT.kept, (unsigned long long)m_bridgeT.duplicate, (unsigned long long)m_bridgeT.fitFailed,
			            (unsigned long long)m_bridgeT.noBuffer, m_bridgeT.maxShift, m_bridgeT.maxTurn);
			out += b;
		}
		return out;
	}
	c5r::Status accept(const uint8_t* image, size_t n) override
	{
		TapFrame f;
		C5R_TRY(readTap(image, n, f));
		ModelScene s;
		ResolveReport rep;
		C5R_TRY(resolve(*m_index, m_lib, f, s, &rep));
		// ticket 4879: the CPU-built draws whose buffers the store holds; a new key whose textures are drawable joins the
		// identity set (the compositor drops it only then: until the set has it, it is tapped and passed)
		CpuResolveReport crep;
		C5R_TRY(resolveCpu(m_cpu, *m_index, f, s, &crep));
		m_cpuRep = crep;
		noteBadDraws(f, rep, crep);   // ticket 5857
		countNoGeometry(f, s, crep);   // ticket 0791
		{
			std::vector<CpuDrawItem> drawable;
			drawable.reserve(s.cpuItems.size());
			for(const CpuDrawItem& it : s.cpuItems)
			{
				if(!m_cpuKeys.count(it.key))
				{
					if(!m_deviceOk || !m_renderer.prepareTextures(it.t0, it.t1))
					{
						m_cpuNoTex++;
						continue;
					}
					m_cpuKeys[it.key] = it.material;
					m_cpuChanged = true;
				}
				drawable.push_back(it);
			}
			s.cpuItems.swap(drawable);
		}
		placeBridges(s);   // ticket 0808: under RoadLayout, the EXE's bridges onto our roads' crossings
		// [Renderer] ServerGreatRiverFacilities: with ID47 on, the SPGR_* bridge is placed on the river section in both
		// the facility-only and the full landmark layer. With ID47 off it keeps the EXE's own pose and shadow.
		riverhouses::Poses houseWidths;
		if(m_greatriverFacilities)
		{
			m_artPoints.clear();
            placeGreatRiverFacilities(s, houseWidths);
			placeCanals(s);
            placeDams(s);
            placeAqueducts(s);
		}
		checkMissed(f, s);   // ticket 0789: the residual flash of the frame drawn before this tap
		// ticket 0789: the keys this tap DROPPED (the offline stand-in for the published sets, R5), and the classes it
		// dropped (with the header's latch: the offline stand-in for the server's mode bits)
		uint32_t droppedBits = 0;
		for(const TapDraw& d : f.draws)
			if(d.flags & VPMTAP_DRAW_DROPPED)
			{
				const uint32_t b = DrawBit(d);
				droppedBits |= b;
				if(!m_own.live)
				{
					VPModelSetKey sk;
					memset(&sk, 0, sizeof(sk));
					sk.key = Wire(d.key);
					sk.bits = (uint8_t)b;
					sk.cls = classOf(d.material);
					m_seenDropped.keys[VPModelHash64(&sk.key, sizeof(sk.key))] = sk;
				}
			}
		m_tap = KeepTap();
		m_tap.present = (int64_t)f.presentCount;
		m_tap.complete = f.truncated == 0;
		m_tap.tappedBits = f.wantBits | f.latchedBits | droppedBits;
		KeepTapBox(m_tap, f.boxFlags, f.boxCalls, f.box);   // ticket 0792: the landmark cull box (the scene pass uses it)
		m_offlineBits = f.latchedBits | droppedBits;
		// Capture the houses in held as well as seen so the history store cannot
		// replay a second copy. Each group inherits the parent bridge's tapDraw.
		if(!houseWidths.empty() || (m_greatriverFacilities && m_houses.loaded.file>=0))
		{
			const size_t before = s.items.size();
			m_houses.append(s, m_lib.files(), houseWidths, m_prepared);
			if(m_grHouseNotes < 3 && s.items.size() > before)
			{
				++m_grHouseNotes;
				RNote("models: Great River bridge houses: %u bridge poses, %u group draws across targets, cities=%d",
				      (unsigned)houseWidths.size(), (unsigned)(s.items.size()-before), m_citiesEnabled ? 1 : 0);
			}
		}
        if(m_greatriverFacilities) publishLandmarkFx();
		// ticket 0709 / 0789: per pass (0 scene, 1 reflection with the store), every instance the tap holds on the pass's
		// target (any flag) and its main camera
		for(int p = 0; p < 2; ++p)
		{
			PassStore& ps = m_ps[p];
			ps.held.clear();
			ps.haveVp = false;
			ps.seen.clear();
			ps.pending = false;
			ps.target = storeActive(p) ? TargetOf(s, p) : -1;
			if(ps.target < 0)
				continue;
			forEachKeepInstance(s, (uint32_t)ps.target, [&](bool, uint32_t, uint32_t, uint64_t id, const Float4&) { ps.held.insert(id); });
			ps.haveVp = mainCamera(f, s, (uint32_t)ps.target, ps.tapVp);
		}
		m_tapHandRecs = m_tapHandInst = 0;
		if(!m_drawAll)
		{
			// the records the compositor DROPPED; ticket 0788: a HELD record (drawn by the EXE in the tap's own frame, dropped
			// from the next one), the server draws this tap in the next frame (lategame-model-flash.md); ticket 0789 (R5): the
			// passed ones of a key the compositor drops at P (drawsAtP, which takes ServerDrawsRecord first)
			std::vector<DrawItem> keep;
			keep.reserve(s.items.size());
			for(const DrawItem& it : s.items)
				if(it.tapDraw < f.draws.size() && drawsAtP(f.draws[it.tapDraw], f, it.instanceCount, false))
					keep.push_back(it);
			s.items.swap(keep);
			// ticket 0845: the hole R5's rule for CPU-built records can leave (srv_model_r5.h): a key whose passed record
			// R5 left to the EXE in the previous tap and that this tap (the very next Present) holds DROPPED without HELD:
			// the compositor dropped it in this tap's frame without its hold, and the server did not draw it there
			if(m_r5Left.left())
				for(const CpuDrawItem& it : s.cpuItems)
					if(it.tapDraw < f.draws.size() &&
					   m_r5Left.isHole((int64_t)f.presentCount, CpuKeyHash(it.key), f.draws[it.tapDraw].flags))
						m_r5Cpu.holes++;
			m_r5Left.next((int64_t)f.presentCount);
			const uint64_t skippedBefore = m_r5Cpu.skipped;
			std::vector<CpuDrawItem> keepCpu;
			for(const CpuDrawItem& it : s.cpuItems)
				if(it.tapDraw < f.draws.size() && drawsAtP(f.draws[it.tapDraw], f, it.instanceCount, true))
					keepCpu.push_back(it);
			if(m_r5Cpu.skipped != skippedBefore)
				m_r5Cpu.skipFrames++;
			s.cpuItems.swap(keepCpu);
		}
		m_scene = std::move(s);
		// ticket 0789: the instances this tap draws on the scene target (the residual-flash check of its frame)
		m_frameTapIds.clear();
		{
			const int t0 = TargetOf(m_scene, 0);
			if(t0 >= 0)
				forEachKeepInstance(m_scene, (uint32_t)t0, [&](bool, uint32_t, uint32_t, uint64_t id, const Float4&) { m_frameTapIds.insert(id); });
		}
		// ticket 4882: the tap's own camera rows, kept before draw() puts the frame's camera in
		keepTapCamera(m_scene, m_tapRows);
		// ticket 0709 / 0789: the instances this tap draws, as the sightings each pass commits once it draws this tap: own
		// copies, made now (before any camera is put in)
		m_keepPresent = (int64_t)f.presentCount;
		for(int p = 0; p < 2; ++p)
		{
			PassStore& ps = m_ps[p];
			if(ps.target < 0)
				continue;
			try
			{
				makeSightings(f, (uint32_t)ps.target, ps.seen);
				ps.pending = true;
			}
			catch(...)
			{
				ps.seen.clear();   // no memory: this tap gives no sightings (the store keeps what it has)
				ps.pending = false;
			}
		}
		if(++m_acceptsSincePoolSweep >= 256)
			sweepPool();
		m_haveScene = true;
		m_lastReport = rep;
		return c5r::Status::Ok();
	}
	c5r::Status draw(ID3D11DeviceContext* ctx, int pass, ID3D11RenderTargetView* rtv, ID3D11DepthStencilView* dsv, uint32_t w,
	                 uint32_t h, const FrameTextures& ft, LayerDrawStats* st) override
	{
		if(st)
			*st = LayerDrawStats();
		if(!m_haveScene || !m_deviceOk)
			return c5r::Status::Ok();
		const int target = targetOf(pass);
		// ticket 0709 / 0789: the pass's store: the drawn tap's sightings and R3's evidence first (once per tap), then the
		// stored instances this frame draws besides the tap's own
		size_t kept = 0;
		KeepStats kst;
		PassStore& ps = m_ps[pass ? 1 : 0];
		const bool active = storeActive(pass) && target >= 0 && target == ps.target;
		KeepTap tap = m_tap;
		tap.ownedBits = m_own.live ? m_own.bits : m_offlineBits;
		if(pass)
			tap.boxExact = false;   // ticket 0792: the exact box is the scene walk's (the reflection's store keeps the rebuilt box)
		if(active)
		{
			if(ps.pending)
			{
				ps.keep.commit(tap, &ps.held, ps.haveVp ? ps.tapVp : nullptr, ft.wrapPeriod, ps.seen);
				ps.pending = false;
				ps.seen.clear();
				if(pass == 0 && st)
				{
					st->handOverRecs = m_tapHandRecs;   // the R5 records of this tap, counted once (its first scene pass)
					st->handOverInst = m_tapHandInst;
				}
			}
			kept = buildKept(ps, (uint32_t)target, tap, ft, &kst, pass == 0 ? &m_frameKeptIds : nullptr);
		}
		// the residual-flash check (checkMissed), with or without the store: this scene pass's drawn instances and camera
		if(pass == 0 && target >= 0 && ft.haveViewProj)
		{
			if(!active)
				m_frameKeptIds.clear();
			memcpy(m_frameVp, ft.viewProj, sizeof(m_frameVp));
			m_frameTap = tap.present;
			m_haveFrame = true;
		}
		if(st && pass == 0)
		{
			st->missed = m_missed;
			st->missedKnown = m_missedKnown;
			st->missedFrames = m_missedFrames;
			st->missedLandmarks = m_missedLm;   // ticket 0792
			st->missedChecked = m_missedChecked;
		}
		if(st && active)
		{
			st->keptInst = (uint32_t)kept;
			st->keepCandidates = kst.candidates;
			st->keepEntries = (uint32_t)ps.keep.size();
			st->keptReentry = kst.reentry;
			st->keptAbsent = kst.absent;
			st->keptCut = kst.cut;
			st->sameCamera = kst.sameCamera;
			st->tapCut = !tap.complete;
			st->storeRemoved = ps.keep.removed();
			st->storeEvicted = ps.keep.evicted();
			st->storeBytes = (uint64_t)ps.keep.size() * (sizeof(Keep::Entry) + 32) + (pass == 0 ? m_poolBytes : 0);
			st->storePool = (uint32_t)m_pool.size();
			const auto& xc = ps.keep.exactCounters();   // ticket 0792
			st->exactTaps = xc.taps;
			st->exactRefused = xc.refusedTaps;
			st->exactOutside = xc.outside;
			st->exactRemoved = xc.removed;
			st->exactOutsideMax = xc.outsideMax;
			st->exactNoEvidence = xc.noEvidence;
			noteStore(pass, kst, ps.keep.evicted(), !tap.complete);
		}
		if((m_scene.items.empty() && m_scene.cpuItems.empty() && !kept) || target < 0)
			return c5r::Status::Ok();
		ViewInput v;
		if(m_greatriverFacilities) {
            v.riverSeconds = QpcToMs(Qpc()) * .001;
            v.riverWaves[0]=ft.riverWaves[0];
            v.riverWaves[1]=ft.riverWaves[1];
            const int binding=(v.riverWaves[0]?1:0)|(v.riverWaves[1]?2:0);
            if(binding!=m_waveBinding){
                RNote("SPGR aqueduct water: slope textures smooth=%d rough=%d",binding&1,binding>>1);
                m_waveBinding=binding;
            }
            const int mode=sunlit::riverState().load();
            v.aqueductSunlit=mode==sunlit::On || mode==sunlit::Pending;
        }
		v.pass = pass ? DrawPass::Reflection : DrawPass::Scene;
		v.target = (uint32_t)target;
		v.rtv = rtv;
		v.dsv = dsv;
		v.viewport.Width = (float)w;
		v.viewport.Height = (float)h;
		v.viewport.MaxDepth = 1.0f;
		EnvInput env;
		for(int i = 0; i < 5; ++i)
			env.frame[i] = ft.t[i];
		// ticket 4882: t2-t4 by identity, t5 / t6 / t9 from the install; t7 / t8 the server's fog, else white / black
		m_inputs.fill(m_scene, (uint32_t)target, env);
		if(!env.frame[kFrameFogMask])
			env.frame[kFrameFogMask] = m_inputs.white();
		if(!env.frame[kFrameCloudBase])
			env.frame[kFrameCloudBase] = m_inputs.black();
		CameraShift cam;
		if(ft.haveViewProj)
		{
			FrameCamera fc;
			fc.viewProj = ft.viewProj;
			fc.overlayProj = ft.haveFog ? ft.overlayProj : nullptr;
			fc.fowAnim = ft.haveFog ? ft.fowAnim : nullptr;
			fc.eye = ft.haveEye ? ft.eye : nullptr;   // ticket 0598: PS cb1 row 16, the main view's eye in both passes
			fc.width = w;
			fc.height = h;
			// ticket 0652 (city-renderer.md 17): each tapped constant at the wrap copy of this camera it was tapped through
			fc.wrapPeriod = ft.wrapPeriod;
			fc.overlayProjWrap[0] = ft.haveFog ? ft.overlayProjWrap[0] : nullptr;
			fc.overlayProjWrap[1] = ft.haveFog ? ft.overlayProjWrap[1] : nullptr;
			applyFrameCamera(m_scene, (uint32_t)target, fc, m_tapRows, &cam);
			noteWrap(pass, cam, ft.wrapPeriod);
		}
		DrawReport rep;
		c5r::Status s = m_scene.items.empty() && m_scene.cpuItems.empty() ? c5r::Status::Ok()
		                                                                  : m_renderer.draw(ctx, m_scene, v, env, &rep);
		if(s.ok() && kept)
		{
			// ticket 0709: the kept instances at the frame's camera (each constant at its wrap copy, as the tap's), after the
			// tap's own; their cubes by identity as the tap's
			m_inputs.fill(ps.kept, (uint32_t)target, env);
			applyFrameCamera(ps.kept, (uint32_t)target, keptCamera(ft, w, h), ps.keptRows, nullptr);
			DrawReport rk;
			s = m_renderer.draw(ctx, ps.kept, v, env, &rk);
			rep.items += rk.items;
			rep.drawn += rk.drawn;
			rep.skipped += rk.skipped;
			rep.envMissing += rk.envMissing;
		}
		if(st)
		{
			st->camConsts = cam.consts;
			st->wrapConsts = cam.wrapConsts;
			st->unfitConsts = cam.unfitConsts;
			st->shiftN = cam.n;
			st->shiftPxSum = cam.sumPx;
			st->shiftPxMax = cam.maxPx;
			st->items = rep.items;
			st->drawn = rep.drawn;
			st->skipped = rep.skipped;
			st->envMissing = rep.envMissing;
			st->unknownDraws = pass == 0 ? m_scene.unknownDraws : 0;
			st->problems = (uint32_t)rep.problems.size();
			st->envUnknown = m_inputs.counts().unknown;
			st->palNonFinite = rep.paletteNonFinite;   // ticket 5234
			st->palZeroBones = rep.paletteZeroBones;
			st->palViewsMade = rep.paletteViewsMade;
			st->palBadFile = rep.paletteBadFile;
		}
		if(rep.paletteNonFinite || rep.paletteZeroBones)
		{
			// ticket 5234 (fork #52): a skinned record whose used bones are not finite (not drawn) or all zero (drawn as the
			// EXE would: its vertices weighted to such a bone land at the world origin); at most every 10 s
			m_palBad += rep.paletteNonFinite + rep.paletteZeroBones;
			const int64_t now = Qpc();
			if(m_palBadQpc == 0 || QpcToMs(now - m_palBadQpc) >= 10000.0)
			{
				m_palBadQpc = now;
				const std::string file = rep.paletteBadFile >= 0 && (size_t)rep.paletteBadFile < m_lib.files().size()
				                             ? m_lib.files()[(size_t)rep.paletteBadFile].gr2
				                             : std::string("?");
				RNote("LOUD: models: the %s pass's tap frame %llu holds skinned instances whose palette rows are not "
				      "finite (%u, not drawn) or all zero for a used bone (%u, drawn), the first in %s (%llu so far; ticket "
				      "5234, at most every 10 s)",
				      pass ? "reflection" : "scene", (unsigned long long)m_scene.frameSeq, rep.paletteNonFinite,
				      rep.paletteZeroBones, file.c_str(), (unsigned long long)m_palBad);
			}
		}
		return s;
	}
	bool drawFacilityShadowMask(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* rtv, uint32_t w, uint32_t h,
	                            const float* shadowMatrix0, FacilityShadowReport* out) override
	{
		FacilityShadowReport local;
		if(!out)
			out = &local;
		*out = FacilityShadowReport();
		if(!m_greatriverFacilities)
			return false;   // ID47 off: the bridge keeps the EXE's own pose and shadow
		if(!kGreatRiverFacilityServerShadow)
			return false;   // temporarily off: no bridge shadow; the compositor still drops the EXE's old one
		if(!m_deviceOk || !ctx || !rtv || !shadowMatrix0 || !w || !h)
		{
			out->why = "no device, target, size or ShadowMatrix0";
			return false;
		}
		if(!m_renderer.maskReady())
		{
			m_grShadowErrors++;
			if(m_grShadowErrors <= 4)
				RNote("LOUD: models: the Great River facility shadow mask is unavailable: %s",
				      m_programs.maskError().empty() ? "mask programs not ready" : m_programs.maskError().c_str());
			out->why = m_programs.maskError().empty() ? "mask programs not ready" : m_programs.maskError();
			return false;
		}
		c5r::landmarks::FacilityMaskReport rep;
		const std::unordered_set<std::string>* marked = m_facilityMarker ? &m_shadowFiles : nullptr;
		const c5r::Status s = m_renderer.drawFacilityMask(ctx, m_scene, 0, rtv, w, h, shadowMatrix0, marked, &rep);
		if(!s.ok())
		{
			m_grShadowErrors++;
			if(m_grShadowErrors <= 4)
				RNote("LOUD: models: the Great River facility shadow mask failed: %s", s.str().c_str());
			out->why = s.str();
			return false;
		}
		out->items = rep.items;
		out->drawn = rep.drawn;
		out->instances = rep.instances;
		out->why = rep.problem;
		if(rep.drawn)
		{
			m_grShadowFrames++;
			m_grShadowDraws += rep.drawn;
			m_grShadowInstances += rep.instances;
			if(m_grShadowSaid < 4)
			{
				m_grShadowSaid++;
				RNote("models: great river facility shadow mask: %u items, %llu instances, %u draws; cb1 vs=%u ps=%u rows=%u "
				      "threshold=%.4f (scene frame %llu; ShadowMatrix0; the unit shadow merge adds it)",
				      rep.items, (unsigned long long)rep.instances, rep.drawn, rep.vsCb, rep.psCb, rep.cbRows, rep.threshold,
				      (unsigned long long)m_scene.frameSeq);
			}
		}
		return rep.drawn != 0;
	}
	void clearScene() override
	{
		if(m_greatriverFacilities) srveffects::facilityMailbox().clear();
		m_scene = ModelScene();
		m_tapRows.clear();
		m_haveScene = false;
		// ticket 0709 / 0789: a load forgets every sighting, both passes, and the keys seen dropped
		for(PassStore& ps : m_ps)
		{
			ps.keep.clear();
			ps.seen.clear();
			ps.held.clear();
			ps.pending = false;
			ps.haveVp = false;
			ps.target = -1;
			ps.kept = ModelScene();
			ps.keptRows.clear();
		}
		m_seenDropped.keys.clear();
		m_r5Left.clear();   // ticket 0845
		m_haveFrame = false;
		m_frameTapIds.clear();
		m_frameKeptIds.clear();
		m_pool.clear();
		m_poolBytes = 0;
		m_tap = KeepTap();
	}
	void setDrawAll(bool all) override { m_drawAll = all; }
	void setPaletteOwn(bool own) override   // ticket 5234
	{
		m_renderer.setPaletteBuffer(own ? PaletteBuffer::Own : PaletteBuffer::Rows);
	}
	void setKeep(const KeepOptions& o) override   // ticket 0709; 0789: the reflection pass's store only with the store's rules
	{
		m_keepOpt = o;
		m_ps[0].keep.configure(o);
		KeepOptions r = o;
		r.on = o.on && o.store;
		m_ps[1].keep.configure(r);
	}
	void setOwnership(const ModelOwnership& o) override { m_own = o; }   // ticket 0789
	std::string describe() const override
	{
		char b[768];
		const LibraryCounts& c = m_lib.counts();
		size_t prepared = 0;
		for(bool p : m_prepared)
			prepared += p ? 1 : 0;
		const InstallInputs::Counts& ic = m_inputs.counts();
		_snprintf_s(b, sizeof(b), _TRUNCATE,
		            "library %u files (%u ok), %u keys, %u collisions; wire index: %u files failed, %u textures missing, "
		            "%.1f s; open %.0f ms; renderer %s, %llu files drawable (%s), %u prepare failures; GPU %llu bytes; "
		            "PS inputs (4882): %u cube identities (%u cubes of %u names), %u made, %u unknown, %u failed, Buildings "
		            "volume from file %d, TerrainFOW volume from file %d, %.0f ms",
		            c.files, c.filesOk, c.keys, c.keyCollisions, m_index ? m_index->failedFiles() : 0u,
		            m_index ? m_index->missingTextures() : 0u, m_index ? m_index->buildSeconds() : 0.0, m_openMs,
		            m_deviceOk ? "made" : "not made", (unsigned long long)prepared,
		            HasPrepare<ModelRenderer>::value ? "ModelRenderer::prepare" : "assumed: buffers at first draw",
		            m_prepareFailed, (unsigned long long)m_renderer.gpuBytes(), ic.identities, ic.cubes, ic.candidates, ic.made,
		            ic.unknown, ic.failed, ic.buildingsFromFile ? 1 : 0, ic.fowFromFile ? 1 : 0, ic.openMs);
		return b;
	}

private:
	// Ticket 0652: the first record drawn through a wrap copy is noted once. Ticket 0659 (city-renderer.md 17.9): constants
	// more than a quarter wrap period from every copy (a far camera jump between the tap and the frame) are drawn at the
	// nearest copy and noted plainly with the counts, at most every 10 s; only constants more than two periods away (no
	// camera of this map: a fault) draw nothing and are named LOUD, the first time and then at most every 10 s.
	void noteWrap(int pass, const CameraShift& cam, float wrapPeriod)
	{
		const int p = pass ? 1 : 0;
		m_wrapTotal[p] += cam.wrapConsts;
		if(cam.wrapConsts && !m_wrapNoted[p])
		{
			m_wrapNoted[p] = true;
			RNote("models: the %s pass draws %u tapped constant(s) through a wrap copy of the frame's camera (wrap period %.1f; "
			      "ticket 0652; noted once)", p ? "reflection" : "scene", cam.wrapConsts, wrapPeriod);
		}
		const int64_t now = Qpc();
		if(cam.farConsts)
		{
			// ticket 0659: a far camera jump (a minimap click, a jump by a notification or LookAt) is a player's action, no
			// fault: the jump's frame draws the tapped records at the nearest copy; a plain note, at most every 10 s
			m_far[p].consts += cam.farConsts;
			m_far[p].frames++;
			m_far[p].inst += cam.farInstances;
			m_far[p].onScreen += cam.farOnScreen;
			m_far[p].onScreenView0 += cam.farOnScreenView0;
			if(m_far[p].noteQpc == 0 || QpcToMs(now - m_far[p].noteQpc) >= 10000.0)
			{
				m_far[p].noteQpc = now;
				RNote("models: camera jump of more than a quarter wrap period (wrap period %.1f): the %s pass draws %u tapped "
				      "constant(s) at the nearest copy, %u of their %u instance origins in the frame (at view 0: %u) (totals: %llu "
				      "constants in %llu frames, %llu of %llu origins in the frame, at view 0 %llu; ticket 0659, at most every 10 s)",
				      wrapPeriod, p ? "reflection" : "scene", cam.farConsts, cam.farOnScreen, cam.farInstances,
				      cam.farOnScreenView0, (unsigned long long)m_far[p].consts, (unsigned long long)m_far[p].frames,
				      (unsigned long long)m_far[p].onScreen, (unsigned long long)m_far[p].inst,
				      (unsigned long long)m_far[p].onScreenView0);
			}
		}
		if(!cam.unfitConsts)
			return;
		// a fault: tapped rows more than two wrap periods from the frame's camera are no camera of this map
		m_unfitTotal[p] += cam.unfitConsts;
		m_unfitFrames[p]++;
		if(m_unfitLoudQpc[p] == 0 || QpcToMs(now - m_unfitLoudQpc[p]) >= 10000.0)
		{
			m_unfitLoudQpc[p] = now;
			RNote("LOUD: models: %u tapped constant(s) of the %s pass lie more than two wrap periods from the frame's camera "
			      "(wrap period %.1f): no camera of this map, their records are not drawn this frame (totals: %llu constants in "
			      "%llu frames; drawn through a wrap copy %llu)",
			      cam.unfitConsts, p ? "reflection" : "scene", wrapPeriod, (unsigned long long)m_unfitTotal[p],
			      (unsigned long long)m_unfitFrames[p], (unsigned long long)m_wrapTotal[p]);
		}
	}
	// pass 0: the target with the largest area (the scene); pass 1: the largest other one (the water reflection)
	int targetOf(int pass) const { return TargetOf(m_scene, pass); }

	// ---- ticket 0709 ----
	// Every instance of materials 3-5 of `target` in the scene's items and CPU-built items: fn(cpu, index, instance, id, origin)
	template <class Fn>
	static void forEachKeepInstance(const ModelScene& s, uint32_t target, Fn fn)
	{
		for(size_t i = 0; i < s.items.size(); ++i)
		{
			const DrawItem& it = s.items[i];
			if(it.target != target || !KeepMaterial(it.material))
				continue;
			const uint32_t n = it.material == Material::Single ? 1u : it.instanceCount;
			for(uint32_t k = 0; k < n; ++k)
			{
				const size_t r3 = (size_t)it.instRow + (size_t)k * 4 + 3;
				if(r3 >= s.rows.size())
					break;
				const auto id=KeepId(false, it.file, it.part, nullptr, it.material, s.rows[r3]);
				fn(false, (uint32_t)i, k, it.guardBank>0 ? id ^ (uint64_t(1)<<63) : id, s.rows[r3]);
			}
		}
		for(size_t i = 0; i < s.cpuItems.size(); ++i)
		{
			const CpuDrawItem& it = s.cpuItems[i];
			if(it.target != target || !KeepMaterial(it.material))
				continue;
			const uint32_t n = it.material == Material::Single ? 1u : it.instanceCount;
			for(uint32_t k = 0; k < n; ++k)
			{
				const size_t r3 = (size_t)it.instRow + (size_t)k * 4 + 3;
				if(r3 >= s.rows.size())
					break;
				fn(true, (uint32_t)i, k, KeepId(true, 0, 0, &it.key, it.material, s.rows[r3]), s.rows[r3]);
			}
		}
	}
	// A constant's rows 0-3 (the view-projection it was tapped with) as 16 floats
	static bool constCamera(const ModelScene& s, uint32_t c, float vp[16])
	{
		if(c == kNoConst || c >= s.consts.size() || s.consts[c].rows < 4 || (size_t)s.consts[c].firstRow + 4 > s.rows.size())
			return false;
		for(int k = 0; k < 4; ++k)
		{
			const Float4& r = s.rows[s.consts[c].firstRow + k];
			vp[k * 4 + 0] = r.x;
			vp[k * 4 + 1] = r.y;
			vp[k * 4 + 2] = r.z;
			vp[k * 4 + 3] = r.w;
		}
		return true;
	}
	// The tap's main camera on the scene target: the VS cb1 constant most of its draws use (any flag; the wrap views'
	// draws use their own), its rows 0-3 as tapped
	static bool mainCamera(const TapFrame& f, const ModelScene& s, uint32_t target, float vp[16])
	{
		std::map<uint32_t, uint32_t> uses;
		for(const TapDraw& d : f.draws)
			if(d.target == target && d.vsCb1 != kNoConst)
				uses[d.vsCb1]++;
		uint32_t best = kNoConst, n = 0;
		for(const auto& kv : uses)
			if(kv.second > n)
			{
				best = kv.first;
				n = kv.second;
			}
		(void)s;
		if(best == kNoConst || best >= f.consts.size() || f.consts[best].rows < 4 ||
		   (size_t)f.consts[best].firstRow + 4 > f.rows.size())
			return false;
		for(int k = 0; k < 4; ++k)
		{
			const Float4& r = f.rows[f.consts[best].firstRow + k];
			vp[k * 4 + 0] = r.x;
			vp[k * 4 + 1] = r.y;
			vp[k * 4 + 2] = r.z;
			vp[k * 4 + 3] = r.w;
		}
		return true;
	}
	FrameCamera keptCamera(const FrameTextures& ft, uint32_t w, uint32_t h) const
	{
		FrameCamera fc;
		fc.viewProj = ft.viewProj;
		fc.overlayProj = ft.haveFog ? ft.overlayProj : nullptr;
		fc.fowAnim = ft.haveFog ? ft.fowAnim : nullptr;
		fc.eye = ft.haveEye ? ft.eye : nullptr;
		fc.width = w;
		fc.height = h;
		fc.wrapPeriod = ft.wrapPeriod;
		fc.overlayProjWrap[0] = ft.haveFog ? ft.overlayProjWrap[0] : nullptr;
		fc.overlayProjWrap[1] = ft.haveFog ? ft.overlayProjWrap[1] : nullptr;
		return fc;
	}
	// ---- ticket 0808 ----
	// RoadLayout's bridges: with a placer in the slot (srv_extras.h: the roads producer's, only while RoadLayout is in force
	// and its production is), every CPU-built bridge draw (its vertex buffer once seen with the bridge's texture, so its other
	// passes follow) is turned and moved onto our road's crossing of its hex edge (new instance rows appended to the frame's
	// rows), dropped where our layout draws no road across that edge, or kept as tapped; one bridge per edge and target.
	// Without a placer nothing changes (RoadLayout 0: the frame as before, byte for byte).
	// Ticket 5857: single draws that do not fit the buffers they name are left to the EXE (no item, so never a key of the
	// identity set); counted over all taps, the first of each kind said once (D377). The compositor names the bound buffers'
	// real sizes at its first such draw.
	void noteBadDraws(const TapFrame& f, const ResolveReport& rep, const CpuResolveReport& crep)
	{
		m_badEmpty += rep.empty;
		if(!crep.badRange && !crep.badStride)
			return;
		m_badRange += crep.badRange;
		m_badStride += crep.badStride;
		const int32_t at[2] = {crep.firstBadRange, crep.firstBadStride};
		for(int k = 0; k < 2; ++k)
		{
			if(at[k] < 0 || m_badSaid[k] || (size_t)at[k] >= f.draws.size())
				continue;
			m_badSaid[k] = true;
			const TapDraw& d = f.draws[(size_t)at[k]];
			const CpuBuffer* ib = m_cpu.get(GeomKind::Index32, d.key.ib);
			const CpuBuffer* vb = m_cpu.get(GeomKind::Vertex, d.key.vb);
			RNote("LOUD: models: one city mesh draw (wall, Great Wall or bridge) does not fit its buffers and is left to the game, "
			      "the rest of the frame is drawn: %s (frame %llu, draw %d of %zu, %s, indices %u + %u of %zu held, vertex stride %u "
			      "held, buffers %016llx / %016llx); said once per kind, counted as ' bad range= stride= empty=' in the models line",
			      k ? "a wrong vertex stride" : "its index range ends past its index buffer", (unsigned long long)f.frameSeq, (int)at[k],
			      f.draws.size(), d.material == Material::Blocks ? "wall programs" : "single-model programs", d.key.startIndex,
			      d.key.indexCount, ib ? ib->bytes.size() / 4 : (size_t)0, vb ? vb->stride : 0u, (unsigned long long)d.key.ib,
			      (unsigned long long)d.key.vb);
		}
	}
	// Ticket 0791: the accepted taps with a CPU-built draw whose buffers the store lacks (resolveCpu's noGeometry), and of
	// those draws the ones the server must draw (the compositor DROPPED or HELD them): those are missing from both
	// pictures. resolveCpu's rule for a CPU-built draw: an R32 key on the block or material-3 programs no file resolved.
	void countNoGeometry(const TapFrame& f, const ModelScene& s, const CpuResolveReport& crep)
	{
		if(!crep.noGeometry)
			return;
		m_noGeomTaps++;
		std::vector<bool> byFile(f.draws.size(), false);
		for(const DrawItem& it : s.items)
			if(it.tapDraw < byFile.size())
				byFile[it.tapDraw] = true;
		uint64_t holes = 0;
		for(size_t i = 0; i < f.draws.size(); ++i)
		{
			const TapDraw& d = f.draws[i];
			if(!(d.key.flags & kWireIndex32) || (d.material != Material::Blocks && d.material != Material::Single) || byFile[i] ||
			   !ServerDrawsRecord(d.flags))
				continue;
			if(!m_cpu.has(GeomKind::Index32, d.key.ib) || !m_cpu.has(GeomKind::Vertex, d.key.vb))
				holes++;
		}
		if(holes)
		{
			m_noGeomDroppedTaps++;
			m_noGeomDropped += holes;
		}
	}
	void placeBridges(ModelScene& s)
	{
		for(const CpuDrawItem& it : s.cpuItems)
			if(srvextras::IsBridgeTexture(it.t0) && m_bridgeVbs.size() < 4096)
				m_bridgeVbs.insert(it.key.vb);
		const std::shared_ptr<const srvextras::BridgePlacer> pl = srvextras::GetBridgePlacer();
		if(!pl)
		{
			if(m_bridgeGen)
				RNote("models: bridges: no placer (RoadLayout's production withdrawn): the EXE's bridges as tapped");
			m_bridgeGen = 0;
			return;
		}
		if(pl->generation() != m_bridgeGen)
		{
			m_bridgeGen = pl->generation();
			m_bridgeDetail = 0;
			m_bridgeLogged.clear();
			RNote("models: bridges: placer %llu: the EXE's road and rail bridges onto RoadLayout's river crossings (totals so far: "
			     "seen %llu moved %llu dropped %llu kept %llu duplicate %llu fit_failed %llu)",
			     (unsigned long long)m_bridgeGen, (unsigned long long)m_bridgeT.seen, (unsigned long long)m_bridgeT.moved,
			     (unsigned long long)m_bridgeT.dropped, (unsigned long long)m_bridgeT.kept, (unsigned long long)m_bridgeT.duplicate,
			     (unsigned long long)m_bridgeT.fitFailed);
		}
		bool any = false;
		for(const CpuDrawItem& it : s.cpuItems)
			if(m_bridgeVbs.count(it.key.vb))
			{
				any = true;
				break;
			}
		if(!any)
			return;
		std::set<std::pair<uint32_t, uint64_t>> placed;   // (target, edge)
		std::vector<CpuDrawItem> keep;
		keep.reserve(s.cpuItems.size());
		for(const CpuDrawItem& item : s.cpuItems)
		{
			if(!m_bridgeVbs.count(item.key.vb))
			{
				keep.push_back(item);
				continue;
			}
			m_bridgeT.seen++;
			const CpuBuffer* vb = m_cpu.get(GeomKind::Vertex, item.key.vb);
			if(!vb || (size_t)item.instRow + 4 > s.rows.size())
			{
				m_bridgeT.noBuffer++;
				keep.push_back(item);
				continue;
			}
			float rin[16];
			memcpy(rin, &s.rows[item.instRow], sizeof(rin));
			const srvextras::BridgePlaceResult r = pl->place(rin, vb->bytes.data(), vb->bytes.size(), vb->stride);
			const char* what = "kept";
			if(r.fitFailed)
			{
				m_bridgeT.fitFailed++;
				what = "kept (no bridge axis in its mesh)";
				keep.push_back(item);
			}
			else if(r.move == srvextras::BridgeMove::Drop)
			{
				m_bridgeT.dropped++;
				what = "dropped (our layout draws no road across this edge)";
			}
			else if(r.move == srvextras::BridgeMove::Move)
			{
				if(!placed.insert(std::make_pair(item.target, r.edgeKey)).second)
				{
					m_bridgeT.duplicate++;
					what = "dropped (a second bridge on this edge)";
				}
				else
				{
					m_bridgeT.moved++;
					m_bridgeT.maxShift = (std::max)(m_bridgeT.maxShift, r.shift);
					m_bridgeT.maxTurn = (std::max)(m_bridgeT.maxTurn, std::fabs(r.turnDeg));
					CpuDrawItem moved = item;
					moved.instRow = (uint32_t)s.rows.size();
					for(int k = 0; k < 4; ++k)
						s.rows.push_back(Float4{r.rows[4 * k], r.rows[4 * k + 1], r.rows[4 * k + 2], r.rows[4 * k + 3]});
					keep.push_back(moved);
					what = "moved";
				}
			}
			else
			{
				m_bridgeT.kept++;
				what = "kept (not at a hex edge)";
				keep.push_back(item);
			}
			if(m_bridgeDetail < 24 && m_bridgeLogged.insert(item.key.vb ^ ((uint64_t)item.target << 56) ^ (uint64_t)r.move).second)
			{
				m_bridgeDetail++;
				const uint64_t e = r.edgeKey ? r.edgeKey - 1 : 0;
				RLog("models: bridge vb %016llx target %u at (%.1f, %.1f, %.1f): %s; edge plot %llu dir %llu, %.1f from its middle, "
				     "moved %.1f, turned %.1f deg",
				     (unsigned long long)item.key.vb, item.target, rin[12], rin[13], rin[14], what,
				     (unsigned long long)(r.edgeKey ? e / 6 : 0), (unsigned long long)(r.edgeKey ? e % 6 : 0), r.edgeDist, r.shift,
				     r.turnDeg);
			}
		}
		s.cpuItems.swap(keep);
	}

	// Expand each visible anchor in the tapped pass into the body and up to two mouths.
    std::map<uint32_t,std::vector<srveffects::Attachment>> m_landmarkFx;
    std::map<srveffects::FacilityKey,srveffects::FacilityPoint> m_artPoints;

    void loadLandmarkFx()
    {
        m_landmarkFx.clear();
        if(!m_greatriverFacilities) return;
        auto read=[&](const std::string& name,std::vector<uint8_t>& bytes){
            return m_files.read(c5m::basename_lower(name),bytes).ok();
        };
        auto load=[&](uint32_t index,const std::string& name,unsigned mask) {
            const auto& file=m_lib.files()[index];
            if(!file.ok || !IsFacilityFile(file)) return;
            std::vector<uint8_t> xml;
            c5m::FxsAsset asset;
            c5m::Error err;
            if(!read(name,xml) ||
               !c5m::parse_fxsxml(reinterpret_cast<const char*>(xml.data()),xml.size(),asset,&err) ||
               c5m::basename_lower(asset.mesh)!=file.gr2 || asset.timed_triggers.empty()) return;
            c5m::FileInfo info;
            if(!m_lib.landmarkInfo(file,info).ok()) return;
            auto points=srveffects::attachments(asset,info,file.scale,mask,read);
            RNote("models: %s static effect attachments=%u",name.c_str(),unsigned(points.size()));
            if(points.empty()) return;
            auto& dst=m_landmarkFx[index];
            for(const auto& fx:points) {
                if(m_lib.fixtures(index).add(fx.event,fx.local[0],fx.local[1],fx.local[2],fx.scale,fx.states,fx.tint)) continue;
                dst.push_back(fx);
            }
        };
        std::set<uint32_t> registered;
        for(const auto& m:m_lib.models()) {
            if(m.file<0 || m.rows.empty() || m.animated) continue;
            // The EXE places this marker with a random yaw. Only spawn
            // effects from the final oriented piece, including straight canals.
            if(m.file==m_canal[0]) continue;
            registered.insert(m.file);
            unsigned mask=0;
            for(auto row:m.rows) {
                const auto& state=m_lib.landmarkRows()[row].row.state;
                if(state=="UnderConstruction") mask|=2;
                if(state=="Constructed") mask|=4;
                if(state=="Pillaged") mask|=8;
                if(state=="Any" || state.empty()) mask|=14;
            }
            load(m.file,m.name,mask);
        }
        // Variants selected after the landmark tap have no database row.
        // Their adjacent asset must reference the actual selected mesh.
        for(uint32_t i=0;i<m_lib.files().size();++i) {
            const auto& file=m_lib.files()[i];
            if(registered.count(i) || !IsFacilityFile(file)) continue;
            load(i,file.gr2.substr(0,file.gr2.rfind('.'))+".fxsxml",14);
        }
    }

    void placeLandmarkFx(uint32_t file,const Float4* rows,int state)
    {
        auto it=m_landmarkFx.find(file);
        if(it==m_landmarkFx.end() || state<1 || state>3) return;
        for(const auto& fx:it->second) {
            if(!(fx.states&(1u<<state))) continue;
            const auto point=fx.world(rows);
            m_artPoints[srveffects::facilityKey(point,fx.event,fx.scale)]=point;
        }
    }

    void publishLandmarkFx()
    {
        auto& box=srveffects::facilityMailbox();
        std::lock_guard<std::mutex> guard(box.lock);
        box.wanted.swap(m_artPoints);
        ++box.serial;
    }

	int aqAnchor(const DrawItem& d) const
    {
        if(d.material==Material::Instanced && m_aq[0]>=0)
            for(int i:{0,1,2,4,5,6}) if(m_aq[i]==int(d.file)) return i;
        return -1;
    }

    void placeAqueducts(ModelScene& s)
    {
        using namespace spaq;
        if(m_aq[0]<0 || std::none_of(s.items.begin(),s.items.end(),
            [&](const DrawItem& d){return aqAnchor(d)>=0;})) return;
        for(int f:m_aq) if(f<0 || !m_prepared[f]) return;
        const auto beds=std::atomic_load(&spaq::crops());
        const auto pl=srvextras::GetGreatRiverFacilityPlacer();
        if(!pl || pl->grid.w<=0) return;
        const auto& g=pl->grid;
        // One shared scale for every wheel, shaft, flume and pier on this map.
        // Bank width changes placement only. The connecting span takes up the gap.
        const float pitch=std::hypot(g.xx,g.xy), unit=pitch/64.f;
        if(!(pitch>1)) return;
        constexpr float step=1.0471975512f;
        const float base=std::atan2(g.xy,g.xx);
        // Reconcile the height of both ends on sloping banks without scaling the wheel.
        std::unordered_map<int,float> levels;
        std::unordered_map<int,Float4> nodes;
        std::unordered_map<int,int> distance;
        std::vector<int> work;
        for(const auto& item:s.items) {
            int key=aqAnchor(item);
            if(key<0) continue;
            for(uint32_t k=0;k<item.instanceCount;++k) {
                const size_t at=item.instRow+4u*k;
                if(at+3>=s.rows.size()) break;
                const auto& o=s.rows[at+3];
                int plot=g.plot(o.x,o.y);
                if(plot<0) continue;
                if(key>=4) levels[plot]=o.z;
                if(key==0 || key==4) nodes[plot]=o;
                if(key==0 && distance.emplace(plot,0).second) work.push_back(plot);
            }
        }
        // Multi-source shortest paths over finished, visible modules only.
        for(size_t k=0;k<work.size();++k) {
            const int id=work[k], next=distance.at(id)+1;
            auto p=nodes.at(id);
            for(int i=0;i<6;++i) {
                const float a=base+i*step;
                const int j=g.plot(p.x+pitch*std::cos(a),p.y+pitch*std::sin(a));
                if(nodes.count(j) && distance.emplace(j,next).second) work.push_back(j);
            }
        }
        std::vector<DrawItem> out;
        out.reserve(s.items.size());
        for(const auto& item:s.items) {
            const int key=aqAnchor(item);
            if(key<0) {out.push_back(item);continue;}
            for(uint32_t k=0;k<item.instanceCount;++k) {
                const uint32_t at=item.instRow+4*k;
                if(at+3>=s.rows.size()) break;
                const Float4 o=s.rows[at+3];
                const int plot=g.plot(o.x,o.y);
                DrawItem d=item;
                d.instanceCount=1;d.instRow=at;
                if(plot<0) {out.push_back(d);continue;}
                const bool intake=key<4;
                const int state=key%4;
                if(!state && beds) {
                    auto b=beds->find(plot);
                    if(b!=beds->end()) for(const auto& crop:b->second){
                        const int fi=m_crop[crop.variant];
                        if(fi<0 || !m_prepared[fi]) continue;
                        DrawItem q=d;q.file=fi;q.part=0;q.instRow=uint32_t(s.rows.size());
                        const float x=unit*std::cos(crop.angle),y=unit*std::sin(crop.angle);
                        s.rows.push_back({x*crop.width,y*crop.width,crop.dzX,0});
                        s.rows.push_back({-y*crop.depth,x*crop.depth,crop.dzY,0});
                        s.rows.push_back({0,0,unit,0});
                        s.rows.push_back({o.x+crop.dx,o.y+crop.dy,crop.z,o.w});
                        out.push_back(q);
                    }
                }
                int art=-1,era=-1;
                SrvFeed::PlotRecord here{};
                SrvFeed::RiverStyle(plot,art,era,&here);
                unsigned mask=0;
                float edgeZ[6];
                int rank[6]={};
                for(int i=0;i<6;++i) {
                    const float a=base+i*step;
                    int j=g.plot(o.x+pitch*std::cos(a),o.y+pitch*std::sin(a));
                    if(j<0 || j==plot) continue;
                    int ac=-1,ec=-1;
                    SrvFeed::PlotRecord n{};
                    SrvFeed::RiverStyle(j,ac,ec,&n);
                    if((n.fow&1) && (n.improvement==m_aqId || (!intake && n.improvement==m_wheelId)))
                    {
                        mask|=1u<<i;
                        rank[i]=distance.count(j)?distance.at(j):1000000;
                        auto z=levels.find(j);
                        edgeZ[i]=z==levels.end()?o.z:intake?z->second:(o.z+z->second)*.5f;
                    }
                }
                float dzX=0,dzY=0,cutOffset=0,flowSign=1;
                auto emit=[&](int part,Float4 p,float a,float length,uint8_t motion) {
                    const float x=std::cos(a),y=std::sin(a);
                    DrawItem q=d;
                    q.file=m_aq[part];q.part=0;q.instRow=uint32_t(s.rows.size());
                    q.aqueductMotion=motion;
                    q.channelDirection=flowSign;
                    q.intakeSocket=intake && part>=Spur && part<Spur+4;
                    q.spurTurn=cutOffset;
                    q.spurAspect=length/unit;
                    s.rows.push_back({x*length,y*length,dzX,0});
                    s.rows.push_back({-y*unit,x*unit,dzY,0});
                    s.rows.push_back({0,0,unit,0});
                    s.rows.push_back(p);
                    out.push_back(q);
                };
                auto module=[&](int part,Float4 p,float a,float length) {
                    emit(part+state,p,a,length,0);
                    if(!state) emit(part+3,p,a,length,2);
                };
                auto link=[&](Float4 p,int i,float inset) {
                    const float a=base+i*step;
                    const float dx=o.x+pitch*.5f*std::cos(a)-p.x,dy=o.y+pitch*.5f*std::sin(a)-p.y;
                    const float total=std::hypot(dx,dy);
                    if(total<unit) return;
                    const float offset=(std::min)(inset*unit,total*.65f);
                    p.x+=dx*offset/total;p.y+=dy*offset/total;
                    const float len=total-offset;
                    flowSign=(!intake && distance.count(plot) && rank[i]<distance.at(plot))?-1.f:1.f;
                    dzX=(edgeZ[i]-p.z)/32;
                    if(len>unit) {
                        const float chord=std::atan2(dy,dx);
                        // Keep the intake outside the wheel and limit the initial deflection.
                        cutOffset=socketAngle(chord,a)-chord;
                        module(Spur,p,chord,len/32);
                        cutOffset=0;
                    }
                    dzX=0;
                };
                auto homes=[&](Float4 p,float a,float u,float v) {
                    if(state) return;
                    int culture=m_riverCulture.count(art)?m_riverCulture.at(art):3;
                    int slot=m_riverEra.count(era)?m_riverEra.at(era):0;
                    for(auto style:{std::make_pair(culture,slot),std::make_pair(3,slot),std::make_pair(3,0)}) {
                        auto h=m_houses.styles.find(style);
                        if(h==m_houses.styles.end() || !m_prepared[h->second.file]) continue;
                        const auto& set=h->second;
                        const float x=std::cos(a),y=std::sin(a);
                        for(int j=0;j<3;++j) {
                            int group=(plot+j)%4;
                            float sc=set.scale[group]*unit;
                            float dx=(u+(j==2?5.f:0.f))*unit-sc*set.cx[group];
                            float dy=(v+(j==1?5.f:0.f))*unit-sc*set.cy[group];
                            DrawItem q=d;q.material=Material::Blocks;q.file=set.file;
                            q.instRow=uint32_t(s.rows.size());
                            s.rows.push_back({x*sc,y*sc,0,0});s.rows.push_back({-y*sc,x*sc,0,0});
                            s.rows.push_back({0,0,sc,0});
                            s.rows.push_back({p.x+x*dx-y*dy,p.y+y*dx+x*dy,p.z,p.w});
                            for(auto part:set.parts[group]) {q.part=part;out.push_back(q);}
                        }
                        break;
                    }
                };
                const unsigned seed=unsigned(plot)*2654435761u;
                if(!intake) {
                    const auto shape=route(mask);
                    float a=base+shape.rotation*step;
                    if(shape.part==Basin) a-=step*.5f; // +Y inlet faces the connected edge
                    Float4 center=o;
                    if(mask && (shape.part==Straight || shape.part==Bend60 || shape.part==Bend120)) {
                        const int bend=shape.part==Straight?0:shape.part==Bend60?1:2;
                        const float left=edgeZ[(shape.rotation+3)%6], right=edgeZ[(shape.rotation+bend)%6];
                        flowSign=rank[(shape.rotation+3)%6]>rank[(shape.rotation+bend)%6]?-1.f:1.f;
                        center.z=.5f*(left+right);
                        dzX=(right-left)/64;
                        if(bend) dzY=dzX*std::tan(bend*step*.5f);
                    }
                    module(shape.part,center,a,unit);
                    if(!state && shape.part==Divider)
                        for(int i=0;i<6;++i) if(mask&(1u<<i))
                            out[out.size()-2].tankOutlets.push_back(base+i*step-a);
                    if(shape.part==Basin || shape.part==Divider) {
                        for(int i=0;i<6;++i) if(mask&(1u<<i)) link(o,i,shape.part==Basin?4.62f:6.13f);
                        if(shape.part==Basin) {
                            homes(o,a,-20,-10);
                        } else {
                            // Occupy wedges between spokes, even at a six-way junction.
                            const float gap=base+(.5f+float((seed>>16)%6))*step;
                            homes(o,gap,16,-3);
                            homes(o,gap+3*step,16,-3);
                        }
                    } else if(shape.part!=Straight) {
                        // The inner bisector lies between local -X and the outgoing edge.
                        const float inner=a+(shape.part==Bend60?2.f:2.5f)*step;
                        if(shape.part==Bend60) homes(o,inner,19,-3);
                        else homes(o,inner,24,-3);
                    }
                    continue;
                }
                float in[16]={1,0,0,0,0,1,0,0,0,0,1,0,o.x,o.y,o.z,o.w};
                const auto r=pl->place(in);
                if(!r.moved || !std::isfinite(r.surfaceZ)) {out.push_back(d);continue;}
                const float normal=std::atan2(r.rows[1],r.rows[0]);
                for(int side:{1,-1}) {
                    const float a=normal+(side==1?0:3*step);
                    unsigned bank=0;
                    for(int i=0;i<6;++i) if(mask&(1u<<i)) {
                        const float dx=o.x+pitch*.5f*std::cos(base+i*step)-r.targetX;
                        const float dy=o.y+pitch*.5f*std::sin(base+i*step)-r.targetY;
                        if(wheelFacing(dx,dy,r.rows[0],r.rows[1])==side) bank|=1u<<i;
                    }
                    const float shift=.5f*r.width+1.5f*unit;
                    Float4 p{r.targetX-shift*std::cos(a),r.targetY-shift*std::sin(a),r.surfaceZ,o.w};
                    if(!bank && (mask || side<0)) {
                        homes(p,a,-12,-3);
                        continue;
                    }
                    const size_t tank=out.size();
                    module(Wheel,p,a,unit);
                    if(!state) out[tank].tankOutlets.push_back(0.f);
                    // Main stem sections run downstream; their left normal is +X.
                    // The immersed paddle moves along local +Y for positive phase.
                    if(!state) emit(Rotor,p,a,unit,side==1?3:1);
                    homes(p,a,-13,-17);
                    // Shaft and receiving tank stay fixed. Take the shortest path off the bank.
                    const float x=-1.84f*unit,y=-7.12f*unit;
                    p.x+=x*std::cos(a)-y*std::sin(a);
                    p.y+=x*std::sin(a)+y*std::cos(a);
                    for(int i=0;i<6;++i) if(bank&(1u<<i)) {
                        const float theta=base+i*step;
                        const float dx=o.x+pitch*.5f*std::cos(theta)-p.x;
                        const float dy=o.y+pitch*.5f*std::sin(theta)-p.y;
                        if(!state && std::hypot(dx,dy)>2.86f*unit)
                            out[tank].tankOutlets.push_back(std::atan2(dy,dx)-a);
                        link(p,i,4.875f);
                    }
                    if(!state) out[tank+1].tankOutlets=out[tank].tankOutlets;
                }
            }
        }
        s.items.swap(out);
    }

    bool damAnchor(const DrawItem& d) const
    {
        return d.material==Material::Instanced &&
            (int(d.file)==m_dam[0] || int(d.file)==m_dam[1] || int(d.file)==m_dam[8]);
    }
    void placeDams(ModelScene& s)
    {
        if(m_dam[0]<0 || std::none_of(s.items.begin(),s.items.end(),[&](const DrawItem& d){return damAnchor(d);})) return;
        const auto pl=srvextras::GetGreatRiverFacilityPlacer();
        if(!pl) return;
        const auto layout=std::atomic_load(&spdam::current());
        std::vector<DrawItem> out;
        out.reserve(s.items.size());
        for(const auto& item:s.items) {
            if(!damAnchor(item)) {out.push_back(item);continue;}
            for(uint32_t i=0;i<item.instanceCount;++i) {
                const size_t at=item.instRow+4u*i;
                if(at+3>=s.rows.size()) break;
                const Float4 o=s.rows[at+3];
                float in[16]={1,0,0,0,0,1,0,0,0,0,1,0,o.x,o.y,o.z,o.w};
                auto r=pl->place(in);
                if(!r.moved || !std::isfinite(r.surfaceZ)) continue;
                int art=-1,era=-1,slot=0;
                const int plot=pl->grid.plot(o.x,o.y);
                SrvFeed::PlotRecord record{};
                if(plot>=0 && SrvFeed::RiverStyle(uint32_t(plot),art,era,&record) && m_riverEra.count(era))
                    slot=(std::min)(3,(std::max)(0,m_riverEra.at(era)));
                const bool work=int(item.file)==m_dam[8], ruin=int(item.file)==m_dam[1];
                // Keep the spillways, scaffold and foam in the same local frame as the arch.
                float scale=(r.width+17.f)/32.f,depth=1.38f,height=1.55f;
                if(layout && layout->count(plot)) {
                    const auto& site=layout->at(plot);
                    r.targetX=site.x; r.targetY=site.y; r.surfaceZ=site.z;
                    r.scaleX=1; r.rows[0]=site.nx; r.rows[1]=site.ny;
                    r.rows[4]=-site.ny; r.rows[5]=site.nx;
                    scale=1.69f; depth=1.47f; height=2.22f;
                }
                auto emit=[&](int index,uint8_t motion=0) {
                    const int f=m_dam[index];
                    if(f<0 || !m_prepared[f]) return false;
                    DrawItem d=item;d.file=uint32_t(f);d.part=0;d.instanceCount=1;
                    d.instRow=uint32_t(s.rows.size());d.damMotion=motion;
                    s.rows.push_back({r.rows[0]*scale/r.scaleX,r.rows[1]*scale/r.scaleX,0,0});
                    s.rows.push_back({r.rows[4]*depth,r.rows[5]*depth,0,0});
                    s.rows.push_back({0,0,height,0});
                    s.rows.push_back({r.targetX,r.targetY,r.surfaceZ+(motion ? .15f : 0.f),o.w});
                    if((record.fow&2) && int(item.target)==TargetOf(s,0))
                        {
                            d.localLights={uint8_t(1u<<(work?1:ruin?3:2))};
                            placeLandmarkFx(d.file,&s.rows[d.instRow],work?1:ruin?3:2);
                        }
                    out.push_back(d);return true;
                };
                const int state=(work||ruin)?1:0;
                if(!emit(2*slot+state)) {slot=0;if(!emit(state)) continue;}
                if(work) emit(8+slot/2);
                else if(!ruin) {
                    if(emit(10+slot/2,1)) emit(12+slot/2,2);
                }
            }
        }
        s.items.swap(out);
    }
    void placeCanals(ModelScene& s)
	{
		if(m_canal[0]<0 || spcanal::improvement().load()<0) return;
		const auto layout=std::atomic_load(&spcanal::current());
		if(!layout || layout->plots.empty()) return;
		// Optional state pieces may be absent in older GreatRiver packs.
        auto ready=[&](int n){return m_canal[n]>=0 && m_prepared[m_canal[n]];};
        for(int i=0;i<6;++i) if(!ready(i)) return;
		bool present=false;
		for(const auto& item:s.items) if(int(item.file)==m_canal[0]) { present=true; break; }
		if(!present) return;
		std::vector<DrawItem> out;
		out.reserve(s.items.size());
		for(const DrawItem& item:s.items)
		{
			if(item.material!=Material::Instanced || int(item.file)!=m_canal[0]) { out.push_back(item); continue; }
			for(uint32_t k=0;k<item.instanceCount;++k)
			{
				const uint32_t at=item.instRow+4*k;
				if(size_t(at)+3>=s.rows.size()) break;
				const Float4 o=s.rows[at+3];
				const int plot=layout->grid.plot(o.x,o.y);
				const auto it=layout->plots.find(plot);
				DrawItem d=item;
				d.instanceCount=1;
				if(it==layout->plots.end()) { d.instRow=at; out.push_back(d); continue; }
				int art=-1,era=-1;
				SrvFeed::PlotRecord record{};
				const bool modern=SrvFeed::RiverStyle(uint32_t(plot),art,era,&record) &&
					m_riverEra.count(era) && m_riverEra.at(era)>=2;
				const bool pillaged=spcanal::damaged(record.improvement,spcanal::improvement().load(),
					record.flags,record.improvementState,record.fow);
				// Retain the tapped wrap copy, but discard the EXE's random rotation.
				const int row=plot/layout->grid.w;
				const float cx=layout->grid.ox+(plot%layout->grid.w-(row>>1))*layout->grid.xx+row*layout->grid.yx;
				const float period=layout->grid.w*layout->grid.xx;
				const float wrap=layout->grid.wrap && std::fabs(period)>1 ? std::round((o.x-cx)/period)*period : 0.f;
				for(const auto& pose:it->second)
				{
					const float len=std::sqrt(pose.ax*pose.ax+pose.ay*pose.ay);
					if(len<.0001f) continue;
					d.mirrored=pose.width<0;
					const int base=pose.shape+(modern?3:0);
                    const bool work=!pillaged && record.improvement==spcanal::improvement().load()
                        && (record.fow&1) && record.improvementState==1;
                    const int variant=base+(work?6:pillaged?12:0);
                    const int scaffold=18+(modern?2:0)+pose.shape;
                    const bool addScaffold=work && pose.shape<2;
                    const bool available=ready(variant) && (!addScaffold || ready(scaffold));
                    d.file=uint32_t(m_canal[available?variant:base]);
					d.part=0;
					d.instRow=uint32_t(s.rows.size());
					s.rows.push_back({pose.ax,pose.ay,pose.dz,0});
					s.rows.push_back({-pose.ay*pose.width/len,pose.ax*pose.width/len,pose.dy,0});
					s.rows.push_back({0,0,pose.height,0});
					s.rows.push_back({pose.x+wrap,pose.y,pose.z,o.w});
                    if((record.fow&2) && int(item.target)==TargetOf(s,0))
                        {
                            d.localLights={uint8_t(1u<<(work?1:pillaged?3:2))};
                            placeLandmarkFx(d.file,&s.rows[d.instRow],work?1:pillaged?3:2);
                        }
                    out.push_back(d);
                    if(available && addScaffold) {
                        auto frame=d;
                        frame.localLights.clear();
                        frame.file=uint32_t(m_canal[scaffold]);
                        out.push_back(frame);
                    }
				}
			}
		}
		s.items.swap(out);
	}

	// [Renderer] ServerGreatRiverFacilities (ID47): the Great River's own landmark facilities (the SPGR_*.gr2 bridge) are
	// drawn on the final river cross-section instead of at the plot centre. For each tapped instanced landmark record of
	// such a file, the placer (published by the render scene from its RiverPlan) returns new world rows: moved to the
	// bank-to-bank midpoint of the nearest main-channel section, turned about Z onto the section's normal and scaled
	// along local X by water width / 22.506. The rows are replaced in place (one placement per instance block; the same
	// block may be shared by several parts). Z stays the EXE's. No placer / no section nearby: the rows stay as tapped.
	void placeGreatRiverFacilities(ModelScene& s, riverhouses::Poses& houseWidths)
	{
		const std::shared_ptr<const srvextras::GreatRiverFacilityPlacer> pl = srvextras::GetGreatRiverFacilityPlacer();
		if(!pl)
		{
			m_grGen = 0;
			return;
		}
		if(pl->generation() != m_grGen)
		{
			m_grGen = pl->generation();
            m_guardLogged.clear();
			m_grDetail = 0;
			RNote("models: great river facilities: placer %llu (bridge axis = river section normal; moved %llu kept %llu no_section %llu so far)",
			      (unsigned long long)m_grGen, (unsigned long long)m_grMoved, (unsigned long long)m_grKept,
			      (unsigned long long)m_grNoSection);
		}
		// Give each bank a private block. Shadow, reflection and history all use
		// the same two records. Keep the original rows available for shared taps.
		std::vector<DrawItem> otherBanks;
		std::set<std::pair<uint32_t, uint32_t>> done;
		for(DrawItem& it : s.items)
		{
			if(it.material != Material::Instanced) continue;
			if(it.file >= m_lib.files().size() || !IsFacilityFile(m_lib.files()[it.file])) continue;
			const auto& asset=m_lib.files()[it.file];
			if(guard::model(asset.gr2) && asset.layout.form==VertexForm::Half20 && asset.layout.parts.size()==1)
			{
				const size_t block=size_t(it.instanceCount)*4, first=it.instRow;
				if(!block || first+block>s.rows.size()) continue;
				// A single tap can batch different river shapes. Split before
                // choosing a mesh so every pass uses the same per-plot layout.
                const DrawItem original=it;
                bool emitted=false;
                auto emit=[&](int file,int8_t side,const float* rows) {
                    auto item=original;
                    item.instanceCount=1;
                    item.guardBank=side;
                    item.file=uint32_t(file);
                    item.instRow=uint32_t(s.rows.size());
                    s.rows.resize(s.rows.size()+4);
                    std::memcpy(&s.rows[item.instRow],rows,16*sizeof(float));
                    if(emitted) otherBanks.push_back(item);
                    else {it=item; emitted=true;}
                };
                for(size_t j=0;j<block;j+=4) {
                    float input[16],neg[16],pos[16];
                    std::memcpy(input,&s.rows[first+j],sizeof(input));
                    const auto& g=pl->grid;
                    const int plot=g.plot(input[12],input[13]);
                    const auto site=pl->forts.find(plot);
                    float angle=0;
                    const char* kind=site==pl->forts.end()?nullptr:site->second.layout(angle);
                    auto report=[&](const char* mesh) {
                        if(plot<0 || !m_guardLogged.insert(plot).second) return;
                        RNote("SPGR guard (%d,%d) edges=%u wet=%d layout=%s mesh=%s",
                              plot%g.w,plot/g.w,site==pl->forts.end()?0u:site->second.edges,
                              site==pl->forts.end()?-1:site->second.wet,kind?kind:"straight",mesh);
                    };
                    if(kind) {
                        const auto f=m_forts.find(guard::variant(asset.gr2,kind));
                        const float unit=std::hypot(g.xx,g.xy)/64.f;
                        if(f!=m_forts.end() && m_prepared[f->second] && unit>0) {
                            const float x=unit*std::cos(angle),y=unit*std::sin(angle);
                            const float rows[]={x,y,0,0,-y,x,0,0,0,0,unit,0,
                                                input[12],input[13],input[14],input[15]};
                            report(m_lib.files()[f->second].gr2.c_str());
                            emit(f->second,0,rows);
                            continue;
                        }
                    }
                    report(asset.gr2.c_str());
                    const auto pose=pl->place(input);
                    if(pose.moved && pose.scaleX>0) {
                        std::memcpy(neg,pose.rows,sizeof(neg));
                        guard::banks(neg,pos,pose.scaleX,pose.width);
                        emit(original.file,-1,neg);
                        emit(original.file,1,pos);
                    } else emit(original.file,0,input);
                }
                continue;
			}
			if(int(it.file)==m_canal[0] || damAnchor(it) || aqAnchor(it)>=0) continue;
			if(!done.insert(std::make_pair(it.instRow, it.instanceCount)).second) continue;
			for(uint32_t k = 0; k < it.instanceCount; ++k)
			{
				const size_t at = (size_t)it.instRow + (size_t)k * 4u;
				if(at + 4u > s.rows.size()) break;
				float in[16];
				for(int j = 0; j < 4; ++j)
				{
					const Float4& f = s.rows[at + (size_t)j];
					in[4 * j] = f.x; in[4 * j + 1] = f.y; in[4 * j + 2] = f.z; in[4 * j + 3] = f.w;
				}
				const srvextras::GreatRiverFacilityPlaceResult r = pl->place(in);
				m_grSeen++;
				if(!r.moved)
				{
					if(r.noSection) m_grNoSection++;
					else m_grKept++;
					if(m_grDetail < 8)
					{
						m_grDetail++;
						RNote("models: great river facility: kept at (%.2f, %.2f): no section within reach (distance %.2f, width %.2f)",
						      in[12], in[13], r.distance, r.width);
					}
					continue;
				}
				for(int j = 0; j < 4; ++j)
				{
					Float4& f = s.rows[at + (size_t)j];
					f.x = r.rows[4 * j]; f.y = r.rows[4 * j + 1]; f.z = r.rows[4 * j + 2]; f.w = r.rows[4 * j + 3];
				}
				const auto* bridge=riverhouses::bridge(m_lib.files()[it.file].gr2);
                if(bridge || m_landmarkFx.count(it.file))
				{
					riverhouses::Pose pose{r.width,3,bridge?bridge->defaultEra:0};
					int art=-1, era=-1;
					const int plot=pl->grid.plot(in[12],in[13]);
					SrvFeed::PlotRecord record{};
					if(plot>=0 && SrvFeed::RiverStyle((uint32_t)plot,art,era,&record))
					{
						if(m_riverCulture.count(art)) pose.culture=m_riverCulture.at(art);
						if(m_riverEra.count(era)) pose.era=m_riverEra.at(era);
					}
					if(record.fow&1)
					{
						if((record.flags&2) || record.improvementState==3) pose.state=3;
						else if(record.improvementState==1) pose.state=1;
						pose.visible=(record.fow&2)!=0;
					}
					// Native landmark states already select the corresponding GR2.
                    const int modelState=riverhouses::crossingState(m_lib.files()[it.file].gr2);
                    if(modelState!=2) pose.state=modelState;
                    if(pose.visible && int(it.target)==TargetOf(s,0))
                        {
                        const auto& fx=m_lib.files()[it.file].fixtures;
                        if(!fx.bowls.empty() || !fx.lamps.empty()) {
                            if(it.localLights.empty()) it.localLights.resize(it.instanceCount);
                            it.localLights[k]=uint8_t(1u<<pose.state);
                            it.lightsOnly=riverhouses::Houses::fishingState(m_lib.files()[it.file])!=0;
                        }
                        placeLandmarkFx(it.file,&s.rows[at],pose.state);
                    }
                    if(bridge) houseWidths[(uint32_t)at]=pose;
				}
				m_grMoved++;
				m_grMaxShift = (std::max)(m_grMaxShift, r.shift);
				m_grMaxYaw = (std::max)(m_grMaxYaw, std::fabs(r.yawDeg));
				m_grMinScale = (std::min)(m_grMinScale, r.scaleX);
				m_grMaxScale = (std::max)(m_grMaxScale, r.scaleX);
				if(m_grDetail < 8)
				{
					m_grDetail++;
					RNote("models: great river facility: (%.2f, %.2f) -> (%.2f, %.2f): shift %.2f, yaw %.1f deg, scaleX %.3f "
					      "(water width %.2f, section %.2f away)",
					      in[12], in[13], r.targetX, r.targetY, r.shift, r.yawDeg, r.scaleX, r.width, r.distance);
				}
			}
		}
		s.items.insert(s.items.end(),otherBanks.begin(),otherBanks.end());
	}
	// ---- ticket 0789 ----
	// The residual flash: tap P arrives after frame P was drawn (from tap P - 1 and the store). Its DROPPED instances on the
	// scene target whose origin lies on screen at frame P's camera and that frame P did not draw were drawn by nobody in
	// frame P: counted (missed), split by whether the store held them (missedKnown). Under exact lockstep this is the
	// owner's flash measured in the server (0788's diagnostic, made a counter); not exact for an instance whose origin is
	// off screen while its body shows, or one entering where the frame's camera differs from tap P's.
	void checkMissed(const TapFrame& f, const ModelScene& s)
	{
		if(!m_haveFrame || (int64_t)f.presentCount != m_frameTap + 1)
			return;
		m_haveFrame = false;
		const int target = TargetOf(s, 0);
		if(target < 0)
			return;
		uint64_t miss = 0;
		forEachKeepInstance(s, (uint32_t)target, [&](bool cpu, uint32_t index, uint32_t, uint64_t id, const Float4& o) {
			const uint32_t td = cpu ? s.cpuItems[index].tapDraw : s.items[index].tapDraw;
			if(td >= f.draws.size() || !(f.draws[td].flags & VPMTAP_DRAW_DROPPED))
				return;
			if(m_frameTapIds.count(id) || m_frameKeptIds.count(id))
				return;
			const float* m = m_frameVp;
			const float cx = o.x * m[0] + o.y * m[4] + o.z * m[8] + m[12];
			const float cy = o.x * m[1] + o.y * m[5] + o.z * m[9] + m[13];
			const float cw = o.x * m[3] + o.y * m[7] + o.z * m[11] + m[15];
			if(!(cw > 1e-6f) || std::fabs(cx / cw) > 1.0f || std::fabs(cy / cw) > 1.0f)
				return;
			miss++;
			if(m_ps[0].keep.has(id))
				m_missedKnown++;
			if(DrawBit(f.draws[td]) == VPMODE_LANDMARKS)
				m_missedLm++;   // ticket 0792: of the landmark class (the box under the patch covers it)
		});
		m_missedChecked++;
		m_missed += miss;
		if(miss)
			m_missedFrames++;
	}
	// The pass's store is active: the scene pass with the keep on; the reflection pass only with the store's rules
	bool storeActive(int pass) const { return m_keepOpt.on && (pass == 0 || m_keepOpt.store); }
	// R5 (architect-2026-11-25-retained-world.md 6.3): a record of tap C the server draws at P: every DROPPED one; with
	// the store's rules also a PASSED one (not unhashed) whose key the compositor drops at P: in the identity set of tap
	// C's setGeneration (the set P's drops use; offline: a key seen dropped since the load) for its class, under a mode
	// bit the compositor latches for P (live: the server's mode bits; offline: tap C's latch and dropped classes). A
	// record the EXE draws as well lands on the same pixels; one drawn by neither is the flash. Ticket 0845 (cpuBuilt: a
	// CpuDrawItem's record): a CPU-built record passed although its key was in the set under a latched bit is left to the
	// EXE (srv_model_r5.h: the compositor lacked a section entry; under 0788's hold the EXE draws it at P), counted
	// `skipped`; C5_RENDER_MODELS_R5_CPU_PASSED=1 (diagnostic) draws it as before, counted `drawn` (the double).
	bool drawsAtP(const TapDraw& d, const TapFrame& f, uint32_t instances, bool cpuBuilt)
	{
		if(ServerDrawsRecord(d.flags))   // DROPPED, or HELD (ticket 0788: passed this frame, dropped from the next on)
			return true;
		if(!m_keepOpt.on || !m_keepOpt.store || (d.flags & VPMTAP_DRAW_UNHASHED))
			return false;
		const OwnedKeys* set = nullptr;
		if(m_own.live)
		{
			if(!f.setGeneration || m_own.sets.empty())
				return false;   // no set at P: the compositor drops nothing
			for(size_t i = m_own.sets.size(); i-- > 0 && !set;)
				if(m_own.sets[i].first == f.setGeneration)
					set = m_own.sets[i].second.get();
			if(!set)
				set = m_own.sets.back().second.get();   // a generation older than the history: in doubt, the newest
		}
		else
			set = &m_seenDropped;
		if(!set)
			return false;
		const VPModelKey k = Wire(d.key);
		const VPModelSetKey* sk = set->find(k);
		if(!sk)
			return false;
		const uint8_t cls = classOf(d.material);
		const uint32_t setBits = sk->cls == VPMODEL_CLASS_NONE || sk->cls == cls ? sk->bits : 0u;
		uint32_t bit = PairBit(d.material);
		if(!bit)
			bit = setBits == VPMODE_CITIES || setBits == VPMODE_LANDMARKS ? setBits : 0u;
		if(!bit || !(setBits & bit))
			return false;
		const uint32_t bits = m_own.live ? m_own.bits : m_offlineBits;
		if(!(bits & bit))
			return false;
		if(R5LeavesToExe(d.flags, cpuBuilt))   // ticket 0845
		{
			if(!m_r5CpuOldRule)
			{
				m_r5Cpu.skipped++;
				m_r5Left.leave(CpuKeyHash(d.key));
				return false;
			}
			m_r5Cpu.drawn++;
		}
		m_tapHandRecs++;
		m_tapHandInst += instances;
		return true;
	}
	// Ticket 0845: a CPU-built record's key, hashed as the identity set hashes it
	static uint64_t CpuKeyHash(const WireKey& w)
	{
		const VPModelKey k = Wire(w);
		return VPModelHash64(&k, sizeof(k));
	}
	// A constant's content as a pooled block (shared by content across taps; the pool holds weak references)
	std::shared_ptr<const ConstBlock> pooledConst(const ModelScene& s, uint32_t c,
	                                              std::unordered_map<uint32_t, std::shared_ptr<const ConstBlock>>& local)
	{
		if(c == kNoConst || c >= s.consts.size())
			return nullptr;
		const auto l = local.find(c);
		if(l != local.end())
			return l->second;
		const TapConst& tc = s.consts[c];
		if((size_t)tc.firstRow + tc.rows > s.rows.size())
			return nullptr;
		const Float4* r = tc.rows ? &s.rows[tc.firstRow] : nullptr;
		uint64_t h = r ? VPModelHash64(r, (size_t)tc.rows * sizeof(Float4)) : 0;
		h ^= ((uint64_t)tc.stage << 56) ^ ((uint64_t)tc.rows << 32);
		std::shared_ptr<const ConstBlock> b;
		const auto it = m_pool.find(h);
		if(it != m_pool.end())
		{
			b = it->second.lock();
			if(b && (b->c.stage != tc.stage || b->rows.size() != tc.rows ||
			         (tc.rows && memcmp(b->rows.data(), r, (size_t)tc.rows * sizeof(Float4)))))
				b.reset();   // a hash collision: a block of its own, not pooled
		}
		if(!b)
		{
			auto nb = std::make_shared<ConstBlock>();
			nb->c = tc;
			nb->c.firstRow = 0;
			if(tc.rows)
				nb->rows.assign(r, r + tc.rows);
			b = nb;
			if(it == m_pool.end() || it->second.expired())
			{
				m_pool[h] = b;
				m_poolBytes += (uint64_t)tc.rows * sizeof(Float4) + sizeof(ConstBlock);
			}
		}
		local.emplace(c, b);
		return b;
	}
	void sweepPool()
	{
		m_acceptsSincePoolSweep = 0;
		uint64_t bytes = 0;
		for(auto it = m_pool.begin(); it != m_pool.end();)
		{
			const std::shared_ptr<const ConstBlock> b = it->second.lock();
			if(!b)
				it = m_pool.erase(it);
			else
			{
				bytes += (uint64_t)b->rows.size() * sizeof(Float4) + sizeof(ConstBlock);
				++it;
			}
		}
		m_poolBytes = bytes;
	}
	// The sightings of the drawn records of m_scene (before any camera is put in) on `target`: own copies
	void makeSightings(const TapFrame& f, uint32_t target, std::vector<Keep::Seen>& out)
	{
		out.clear();
		std::map<uint32_t, GroundBox> boxes;   // per VS cb1 constant: the camera it was tapped with
		std::unordered_map<uint32_t, std::shared_ptr<const ConstBlock>> local;
		std::unordered_map<uint32_t, std::shared_ptr<const CpuDrawItem>> cpuLocal;
		const ModelScene& s = m_scene;
		forEachKeepInstance(s, target, [&](bool cpu, uint32_t index, uint32_t inst, uint64_t id, const Float4& o) {
			const uint32_t vs = cpu ? s.cpuItems[index].vsCb1 : s.items[index].vsCb1;
			const uint32_t psc = cpu ? s.cpuItems[index].psCb1 : s.items[index].psCb1;
			const uint32_t instRow = cpu ? s.cpuItems[index].instRow : s.items[index].instRow;
			const uint32_t tapDraw = cpu ? s.cpuItems[index].tapDraw : s.items[index].tapDraw;
			const size_t r0 = (size_t)instRow + (size_t)inst * 4;
			if(r0 + 4 > s.rows.size())
				return;
			auto b = boxes.find(vs);
			if(b == boxes.end())
			{
				float vp[16];
				GroundBox g;
				if(constCamera(s, vs, vp))
					g = CullGroundBox(vp);
				b = boxes.emplace(vs, g).first;
			}
			Keep::Seen sn;
			sn.id = id;
			sn.x = o.x;
			sn.y = o.y;
			sn.box = b->second;
			sn.bit = tapDraw < f.draws.size() ? DrawBit(f.draws[tapDraw]) : ~0u;
			StoredInst& p = sn.payload;
			p.cpu = cpu;
			if(cpu)
			{
				auto c = cpuLocal.find(index);
				if(c == cpuLocal.end())
					c = cpuLocal.emplace(index, std::make_shared<const CpuDrawItem>(s.cpuItems[index])).first;
				p.cpuItem = c->second;
			}
			else
				{
				p.item = s.items[index];
				if(inst != 0) p.item.ferryTravel = 0;
			}
			for(int k = 0; k < 4; ++k)
				p.rows[k] = s.rows[r0 + (size_t)k];
			p.vs = pooledConst(s, vs, local);
			p.ps = pooledConst(s, psc, local);
			out.push_back(std::move(sn));
		});
	}
	// Ticket 0789: R3's still-camera bridging (LOUD) and the memory bound's evictions (LOUD), at most every 10 s per pass
	void noteStore(int pass, const KeepStats& k, uint64_t evicted, bool cut)
	{
		const int p = pass ? 1 : 0;
		const int64_t now = Qpc();
		const bool bridged = k.absent || k.cut;
		if(bridged)
			m_note[p].bridged++;
		if(bridged && k.sameCamera)
		{
			m_note[p].still++;
			if(m_note[p].stillQpc == 0 || QpcToMs(now - m_note[p].stillQpc) >= 10000.0)
			{
				m_note[p].stillQpc = now;
				RNote("LOUD: models: the %s pass's store drew %u instance(s) the drawn tap should have held at a still camera "
				      "(absent %u, cut tap %u%s): a fault in the tap is hidden from the eye, not from the log (R3; totals: %llu such "
				      "frames, %llu bridged frames; ticket 0789, at most every 10 s)",
				      p ? "reflection" : "scene", k.absent + k.cut, k.absent, k.cut, cut ? ", the tap is cut" : "",
				      (unsigned long long)m_note[p].still, (unsigned long long)m_note[p].bridged);
			}
		}
		if(evicted > m_note[p].evicted && (m_note[p].evictQpc == 0 || QpcToMs(now - m_note[p].evictQpc) >= 10000.0))
		{
			m_note[p].evictQpc = now;
			m_note[p].evicted = evicted;
			RNote("LOUD: models: the %s pass's store reached its bound (%llu entries): %llu oldest entries evicted so far "
			      "(render_models_store_max_entries; ticket 0789, at most every 10 s)",
			      p ? "reflection" : "scene", (unsigned long long)m_keepOpt.maxEntries, (unsigned long long)evicted);
		}
	}
	// The kept instances of this frame into ps.kept (one record per instance: its item, its four rows, its constants as
	// tapped), their tapped camera rows into ps.keptRows; the count
	size_t buildKept(PassStore& ps, uint32_t target, const KeepTap& tap, const FrameTextures& ft, KeepStats* kst,
	                 std::unordered_set<uint64_t>* keptIds)
	{
		ps.kept = ModelScene();
		ps.keptRows.clear();
		if(keptIds)
			keptIds->clear();
		if(!storeActive(&ps == &m_ps[1] ? 1 : 0) || !ft.haveViewProj || ps.keep.size() == 0 ||
		   (!ps.haveVp && (!m_keepOpt.store || tap.complete)))
			return 0;
		std::vector<const Keep::Entry*> sel;
		float noVp[16];
		const float* tapVp = ps.tapVp;
		if(!ps.haveVp)
		{
			memcpy(noVp, ft.viewProj, sizeof(noVp));   // a cut tap without a camera: (g) needs only the frame's box
			tapVp = noVp;
		}
		ps.keep.select(tap, ps.held, tapVp, ft.viewProj, ft.wrapPeriod, sel, kst);
		if(sel.empty())
			return 0;
		if(keptIds)
			for(const Keep::Entry* e : sel)
				keptIds->insert(e->id);
		ps.kept.frameSeq = m_scene.frameSeq;
		ps.kept.targets = m_scene.targets;
		std::unordered_map<const ConstBlock*, uint32_t> consts;
		const auto mapConst = [&](const std::shared_ptr<const ConstBlock>& b) -> uint32_t {
			if(!b)
				return kNoConst;
			const auto it = consts.find(b.get());
			if(it != consts.end())
				return it->second;
			TapConst tc = b->c;
			tc.firstRow = (uint32_t)ps.kept.rows.size();
			tc.rows = (uint32_t)b->rows.size();
			ps.kept.rows.insert(ps.kept.rows.end(), b->rows.begin(), b->rows.end());
			const uint32_t idx = (uint32_t)ps.kept.consts.size();
			ps.kept.consts.push_back(tc);
			consts.emplace(b.get(), idx);
			return idx;
		};
		size_t n = 0;
		for(const Keep::Entry* e : sel)
		{
			const StoredInst& r = e->payload;
			if(r.cpu && !r.cpuItem)
				continue;
			const uint32_t row = (uint32_t)ps.kept.rows.size();
			ps.kept.rows.insert(ps.kept.rows.end(), r.rows, r.rows + 4);
			const uint32_t vs = mapConst(r.vs), psc = mapConst(r.ps);
			if(!r.cpu)
			{
				DrawItem it = r.item;
				it.instRow = row;
				it.instanceCount = 1;
				it.target = target;
				it.vsCb1 = vs;
				it.psCb1 = psc;
				ps.kept.items.push_back(it);
			}
			else
			{
				CpuDrawItem it = *r.cpuItem;
				it.instRow = row;
				it.instanceCount = 1;
				it.target = target;
				it.vsCb1 = vs;
				it.psCb1 = psc;
				ps.kept.cpuItems.push_back(it);
			}
			n++;
		}
		keepTapCamera(ps.kept, ps.keptRows);
		return n;
	}
	c5m::SqliteTables m_db;
	c5r::gamefs::GameFiles m_files;
	c5r::cities::ArtCatalogue m_art;
	ModelLibrary m_lib;
	std::unique_ptr<WireIndex> m_index;
	BuildingPrograms m_programs;
	ModelRenderer m_renderer;
	InstallInputs m_inputs;                                  // ticket 4882
	TapCameraRows m_tapRows;                                 // ticket 4882: the tap's VS cb1 rows 0-3 per constant (0598: and 16)
	std::vector<std::set<KeySource>> m_fileSources;
	std::vector<bool> m_prepared;
	size_t m_next = 0;
	uint32_t m_prepareFailed = 0;
	bool m_deviceOk = false;
	bool m_facilitiesOnly = false;         // landmark scope limited to Great River facilities
	bool m_citiesEnabled = false;
	riverhouses::Houses m_houses;
	std::array<int,29> m_aq{};
    std::array<int,3> m_crop{{-1,-1,-1}};
    int m_wheelId=-1, m_aqId=-1;
    int m_waveBinding=-1;
    RiverModelRegistry m_riverModels;
    std::map<std::string,int> m_forts;
    std::set<int> m_guardLogged;
    std::array<int,14> m_dam;
    std::array<int,22> m_canal;
	std::map<int,int> m_riverCulture, m_riverEra;
    unsigned m_grHouseNotes = 0;
	bool m_greatriverFacilities = false;   // ID47: the marked facilities are placed and cast the server shadow
	bool m_landmarksOnly = false;          // ServerLandmarks = 1, ID47 = 0: all landmarks except the marked facilities
	// [Renderer] ServerGreatRiverFacilities: the explicit marker (SP_GreatRiverFacilities.Model); when the table is
	// present it is authoritative, and m_facilityFiles holds its lower-case GR2 base names
	std::unordered_set<std::string> m_facilityFiles, m_shadowFiles;
	bool m_facilityMarker = false;
	ModelScene m_scene;
	bool m_haveScene = false;
	// ticket 0709 / 0789: per pass (0 scene, 1 reflection) the store, the accepted tap's instances and camera and the
	// frame's kept records (PassStore); the options; the accepted tap's header part (KeepTap), its Present, its R5 records;
	// the ownership (R5, the class check), the keys seen dropped and the classes the tap dropped (the offline stand-ins);
	// the constant pool
	PassStore m_ps[2];
	KeepOptions m_keepOpt;
	KeepTap m_tap;
	int64_t m_keepPresent = 0;
	uint32_t m_tapHandRecs = 0, m_tapHandInst = 0;
	ModelOwnership m_own;
	OwnedKeys m_seenDropped;
	uint32_t m_offlineBits = 0;
	std::unordered_map<uint64_t, std::weak_ptr<const ConstBlock>> m_pool;
	uint64_t m_poolBytes = 0;
	uint32_t m_acceptsSincePoolSweep = 0;
	struct StoreNotes
	{
		uint64_t bridged = 0, still = 0, evicted = 0;
		int64_t stillQpc = 0, evictQpc = 0;
	};
	StoreNotes m_note[2];
	// the residual-flash check (checkMissed): the last scene pass's drawn instances, its camera and tap
	std::unordered_set<uint64_t> m_frameTapIds, m_frameKeptIds;
	float m_frameVp[16] = {};
	int64_t m_frameTap = 0;
	bool m_haveFrame = false;
	uint64_t m_missed = 0, m_missedKnown = 0, m_missedFrames = 0, m_missedChecked = 0;
	uint64_t m_missedLm = 0;   // ticket 0792: of m_missed, the landmark class
	bool m_drawAll = false;
	ResolveReport m_lastReport;
	double m_openMs = 0;
	// ticket 4879
	CpuMeshStore m_cpu;
	std::map<WireKey, Material> m_cpuKeys;
	bool m_cpuChanged = false;
	CpuResolveReport m_cpuRep;
	uint32_t m_cpuNoTex = 0;
	uint64_t m_badRange = 0, m_badStride = 0, m_badEmpty = 0;   // ticket 5857 (noteBadDraws)
	bool m_badSaid[2] = {false, false};
	uint64_t m_noGeomTaps = 0, m_noGeomDroppedTaps = 0, m_noGeomDropped = 0;   // ticket 0791 (countNoGeometry)
	// ticket 0845 (drawsAtP, srv_model_r5.h): CPU-built records R5 left to the EXE (skipped, the taps with any) or, with the
	// diagnostic C5_RENDER_MODELS_R5_CPU_PASSED=1, drew as before (drawn: the double); holes: of the keys left, the ones
	// the next tap holds DROPPED without HELD; the keys the last accepted tap left and its Present
	struct R5CpuTotals
	{
		uint64_t skipped = 0, skipFrames = 0, drawn = 0, holes = 0;
	};
	R5CpuTotals m_r5Cpu;
	bool m_r5CpuOldRule = false;
	uint64_t m_palBad = 0;      // ticket 5234: skinned instances with a bad used bone, so far
	int64_t m_palBadQpc = 0;    // the last LOUD line of them
	R5CpuHoles m_r5Left;
	// ticket 0808: RoadLayout's bridges (the placer of srv_extras.h, published by the roads producer)
	std::unordered_set<uint64_t> m_bridgeVbs;   // vertex buffers drawn with the bridge's texture (any pass)
	uint64_t m_bridgeGen = 0;
	uint32_t m_bridgeDetail = 0;                // detail lines written for the placer in force
	std::unordered_set<uint64_t> m_bridgeLogged;  // (vertex buffer, target, outcome) already written for it
	struct BridgeTotals
	{
		uint64_t seen = 0, moved = 0, dropped = 0, kept = 0, duplicate = 0, fitFailed = 0, noBuffer = 0;
		float maxShift = 0, maxTurn = 0;
	};
	BridgeTotals m_bridgeT;
	// [Renderer] ServerGreatRiverFacilities: the SPGR_* facility instances placed on the river cross-section
	uint64_t m_grGen = 0, m_grSeen = 0, m_grMoved = 0, m_grKept = 0, m_grNoSection = 0;
	uint32_t m_grDetail = 0;
	float m_grMaxShift = 0, m_grMaxYaw = 0, m_grMinScale = 1.0f, m_grMaxScale = 1.0f;
	// [Renderer] ServerGreatRiverFacilities: the shadow-mask pass into the unit shadow merge
	uint64_t m_grShadowFrames = 0, m_grShadowDraws = 0, m_grShadowInstances = 0, m_grShadowErrors = 0;
	uint32_t m_grShadowSaid = 0;
	bool m_wrapNoted[2] = {false, false};
	uint64_t m_wrapTotal[2] = {0, 0}, m_unfitTotal[2] = {0, 0}, m_unfitFrames[2] = {0, 0};
	int64_t m_unfitLoudQpc[2] = {0, 0};
	// ticket 0659: per pass, the far jumps' totals and the last note
	struct FarTotals
	{
		uint64_t consts = 0, frames = 0, inst = 0, onScreen = 0, onScreenView0 = 0;
		int64_t noteQpc = 0;
	};
	FarTotals m_far[2];
};

std::unique_ptr<ModelLayer> MakeLayer() { return std::unique_ptr<ModelLayer>(new C5rLayer()); }
struct Registrar
{
	Registrar() { RegisterModelLayerFactory(&MakeLayer); }
} s_registrar;

}  // namespace
}  // namespace srvmodels
#endif  // SRV_MODELS_HAVE_C5R
