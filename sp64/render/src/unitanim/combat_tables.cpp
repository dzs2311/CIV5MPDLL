// combat_tables.cpp - the combat choreography's art tables (epic 0042, issue 4775; combat.h): ArtDefine_UnitMemberCombats
// and ArtDefine_UnitMemberCombatWeapons (combat-choreography.md 6).
#include <algorithm>
#include <cstdlib>

#include "c5r/unitanim/combat.h"

namespace c5r { namespace unitanim {

namespace {
bool truthy(const c5m::DbValue& v) { return !v.null && !v.text.empty() && std::atof(v.text.c_str()) != 0; }
}  // namespace

bool loadCombatTables(c5m::TableSource& db, CombatArtTables& out, std::string& err) {
    return loadCombatTables(db, out, err, nullptr);
}

std::string combatStrikeRule(const CombatTablesInfo& info) {
    return info.vis_kill_columns ? "VisKillStrength per landing"
                                 : "one figure per landing (database has no VisKillStrength columns)";
}

bool loadCombatTables(c5m::TableSource& db, CombatArtTables& out, std::string& err, CombatTablesInfo* info) {
    out.clear();
    err.clear();
    if (info) *info = CombatTablesInfo();
    std::vector<c5m::DbRow> rows;
    c5m::Error e;
    if (!db.rows("ArtDefine_UnitMemberCombats",
                 {"UnitMemberType", "EnableActions", "RushAttackFormation", "LastToDie", "HasShortRangedAttack",
                  "HasLongRangedAttack"},
                 rows, &e)) {
        err = "ArtDefine_UnitMemberCombats: " + e.what;
        return false;
    }
    for (auto& r : rows) {
        if (r.size() != 6 || r[0].null) continue;
        CombatArtRow& row = out[r[0].text];
        if (!r[1].null) {
            const std::string& s = r[1].text;
            size_t at = 0;
            while (at < s.size()) {
                size_t sp = s.find(' ', at);
                std::string w = s.substr(at, sp == std::string::npos ? std::string::npos : sp - at);
                if (!w.empty()) row.enable.insert(w);
                if (sp == std::string::npos) break;
                at = sp + 1;
            }
        }
        row.rush = !r[2].null && !r[2].text.empty();
        row.last_to_die = truthy(r[3]);
        row.ranged = truthy(r[4]) || truthy(r[5]);
    }
    // 4776: the motion columns, NULL or non-positive -> the EXE's defaults (CombatMotion; [C] the DB reader 0x4B8BF0)
    rows.clear();
    if (!db.rows("ArtDefine_UnitMemberCombats",
                 {"UnitMemberType", "MoveRadius", "ShortMoveRadius", "MoveRate", "ShortMoveRate", "TurnRateMin",
                  "TurnRateMax", "ReformBeforeCombat"},
                 rows, &e)) {
        err = "ArtDefine_UnitMemberCombats (motion columns): " + e.what;
        return false;
    }
    for (auto& r : rows) {
        if (r.size() != 8 || r[0].null) continue;
        CombatMotion& m = out[r[0].text].motion;
        auto num = [](const c5m::DbValue& v, float def) {
            const double d = v.null || v.text.empty() ? 0.0 : std::atof(v.text.c_str());
            return d > 0 && d < 1e6 ? static_cast<float>(d) : def;
        };
        m.move_radius = num(r[1], m.move_radius);
        m.short_move_radius = num(r[2], 0.0f);
        m.move_rate = num(r[3], m.move_rate);
        m.short_move_rate = num(r[4], 0.0f);
        m.turn_rate_min = num(r[5], m.turn_rate_min);
        m.turn_rate_max = std::max(num(r[6], m.turn_rate_max), m.turn_rate_min);
        m.reform = r[7].null ? 0 : std::atoi(r[7].text.c_str());
    }
    // 0743: AttackRadius (M1 + 0x0C, default 8.0), half of stock's melee reach (CombatParams::melee_reach). Its own query,
    // and a database without the column (the synthetic test databases) keeps the default
    rows.clear();
    if (db.rows("ArtDefine_UnitMemberCombats", {"UnitMemberType", "AttackRadius"}, rows, &e)) {
        for (auto& r : rows) {
            if (r.size() != 2 || r[0].null) continue;
            const double v = r[1].null || r[1].text.empty() ? 0.0 : std::atof(r[1].text.c_str());
            if (v > 0 && v < 1e6) out[r[0].text].motion.attack_radius = static_cast<float>(v);
        }
    }
    // 6xxx (SP64 gap audit): RangedAttackRadius (default 3 x AttackRadius, positive row overrides; 00500730:409-412).
    // It is the EXE's state-5 FindNear re-acquisition radius (0x63d939 / 0x6435ef). Loaded here; not consumed yet.
    for (auto& kv : out) kv.second.motion.ranged_attack_radius = 3.0f * kv.second.motion.attack_radius;
    rows.clear();
    if (db.rows("ArtDefine_UnitMemberCombats", {"UnitMemberType", "RangedAttackRadius"}, rows, &e)) {
        for (auto& r : rows) {
            if (r.size() != 2 || r[0].null) continue;
            const double v = r[1].null || r[1].text.empty() ? 0.0 : std::atof(r[1].text.c_str());
            if (v > 0 && v < 1e6) out[r[0].text].motion.ranged_attack_radius = static_cast<float>(v);
        }
    }
    // 6xxx (SP64 gap audit): keep every (Index, SubIndex) weapon row. The EXE loads m_aakWeapons[Index][SubIndex]
    // (f_00500730:470-482; LoadWeapon f_004fd4a0:211-225); the table used to be keyed by Index only, so a member with
    // rows for the same Index (25 air/Hover members: machine gun SubIndex 0, bomb/rocket SubIndex 1; MECH's rocket and
    // railgun) lost the first and kept whichever row SQLite returned last. SubIndex is optional so that a hand-made
    // TSV/old mod without the column keeps the old Index-only behaviour.
    using WeaponKey = std::pair<int, int>;   // (Index, SubIndex)
    bool has_sub_index = false;
    rows.clear();
    has_sub_index = db.rows("ArtDefine_UnitMemberCombatWeapons", {"UnitMemberType", "Index", "SubIndex"}, rows, &e);
    std::map<std::string, std::map<WeaponKey, std::string>> weapons;
    rows.clear();
    if (has_sub_index) {
        if (!db.rows("ArtDefine_UnitMemberCombatWeapons",
                     {"UnitMemberType", "Index", "SubIndex", "WeaponTypeTag"}, rows, &e)) {
            err = "ArtDefine_UnitMemberCombatWeapons: " + e.what;
            return false;
        }
        for (auto& r : rows) {
            if (r.size() != 4 || r[0].null || r[1].null) continue;
            const int sub = r[2].null ? 0 : std::atoi(r[2].text.c_str());
            weapons[r[0].text][WeaponKey(std::atoi(r[1].text.c_str()), sub)] =
                r[3].null ? std::string() : r[3].text;
        }
    } else {
        if (!db.rows("ArtDefine_UnitMemberCombatWeapons", {"UnitMemberType", "Index", "WeaponTypeTag"}, rows, &e)) {
            err = "ArtDefine_UnitMemberCombatWeapons: " + e.what;
            return false;
        }
        for (auto& r : rows) {
            if (r.size() != 3 || r[0].null || r[1].null) continue;
            weapons[r[0].text][WeaponKey(std::atoi(r[1].text.c_str()), 0)] =
                r[2].null ? std::string() : r[2].text;
        }
    }
    // 4777: the member's collision byte and attack altitude (unit-combat-server.md "Figure motion (4776)" M1, M6)
    rows.clear();
    if (!db.rows("ArtDefine_UnitMemberCombats", {"UnitMemberType", "HasCollisionAttack", "AttackAltitude"}, rows, &e)) {
        err = "ArtDefine_UnitMemberCombats (4777 columns): " + e.what;
        return false;
    }
    for (auto& r : rows) {
        if (r.size() != 3 || r[0].null) continue;
        CombatArtRow& row = out[r[0].text];
        row.collision = truthy(r[1]);
        const double alt = r[2].null || r[2].text.empty() ? 0.0 : std::atof(r[2].text.c_str());
        if (alt > 0 && alt < 1e6) row.motion.altitude = static_cast<float>(alt);
    }
    // 0685 (additive): the facing turn rates, NULL or non-positive -> the EXE's defaults (CombatMotion), max raised to min.
    // A database without the columns (a scene bundle's or a test's TSV written before 0685) keeps the defaults: VP 5.4.8's
    // rows are all NULL or 15 / 20 (unit-server-scene.md 19.10), so the result is the same; nothing fails
    rows.clear();
    if (!db.rows("ArtDefine_UnitMemberCombats", {"UnitMemberType", "TurnFacingRateMin", "TurnFacingRateMax"}, rows, &e))
        rows.clear();
    for (auto& r : rows) {
        if (r.size() != 3 || r[0].null) continue;
        CombatMotion& m = out[r[0].text].motion;
        auto num = [](const c5m::DbValue& v, float def) {
            const double d = v.null || v.text.empty() ? 0.0 : std::atof(v.text.c_str());
            return d > 0 && d < 1e6 ? static_cast<float>(d) : def;
        };
        m.turn_facing_rate_min = num(r[1], m.turn_facing_rate_min);
        m.turn_facing_rate_max = std::max(num(r[2], m.turn_facing_rate_max), m.turn_facing_rate_min);
    }
    // 6xxx (SP64 gap audit): the remaining combats-table flags. The EXE reads them at 0x00500730
    // (HasLeftRightAttack..OnlyTurnInMovementActions); left_right is the one the choreography consumes here (the naval
    // broadside turn, 0x006371d0) and reface_after_combat gates the post-fight heading/home slots. A database that
    // lacks the columns (an older mod, the tests' hand-made TSV) keeps the old SP64 behaviour: every member refaces
    // (HasRefaceAfterCombat treated as set) and the other flags stay false, the EXE's construction value. Only a
    // present column's value (1/0, NULL as 0) is read as the EXE does.
    rows.clear();
    bool flag_columns_absent = false;
    if (!db.rows("ArtDefine_UnitMemberCombats",
                 {"UnitMemberType", "HasLeftRightAttack", "HasStationaryMelee", "HasStationaryRangedAttack",
                  "HasIndependentWeaponFacing", "HasRefaceAfterCombat", "HasOpponentTracking",
                  "OnlyTurnInMovementActions"},
                 rows, &e))
    {
        rows.clear();
        flag_columns_absent = true;
    }
    for (auto& r : rows) {
        if (r.size() != 8 || r[0].null) continue;
        CombatArtRow& row = out[r[0].text];
        row.left_right = truthy(r[1]);
        row.stationary_melee = truthy(r[2]);
        row.stationary_ranged = truthy(r[3]);
        row.independent_weapon_facing = truthy(r[4]);
        row.reface_after_combat = truthy(r[5]);
        row.opponent_tracking = truthy(r[6]);
        row.only_turn_in_movement = truthy(r[7]);
    }
    // Optional art extension for asymmetric models. Missing rows retain automatic selection.
    rows.clear();
    c5m::Error optional_error;
    if (db.rows("SP64_UnitMemberBroadside", {"UnitMemberType", "FiringSide"}, rows, &optional_error)) {
        for (const auto& r : rows) {
            if (r.size() != 2 || r[0].null || r[1].null) continue;
            auto it = out.find(r[0].text);
            if (it == out.end()) continue;
            if (r[1].text == "RIGHT") it->second.fixed_broadside = -1;
            if (r[1].text == "LEFT") it->second.fixed_broadside = 1;
        }
    }
    // 4777: the weapon columns the special cases read, by (member, Index, SubIndex)
    auto num = [](const c5m::DbValue& v) {
        const double d = v.null || v.text.empty() ? 0.0 : std::atof(v.text.c_str());
        return d > 0 && d < 1e6 ? static_cast<float>(d) : 0.0f;
    };
    std::map<std::pair<std::string, WeaponKey>, CombatWeapon> extra;
    const std::vector<std::string> extra_cols =
        has_sub_index
            ? std::vector<std::string>{"UnitMemberType", "Index", "SubIndex", "IsDropped", "TargetGround",
                                       "ProjectileSpeed", "AreaDamageDelay", "WaitForEffectCompletion", "HitEffect",
                                       "HitEffectScale", "WeaponTypeSoundOverrideTag"}
            : std::vector<std::string>{"UnitMemberType", "Index", "IsDropped", "TargetGround", "ProjectileSpeed",
                                       "AreaDamageDelay", "WaitForEffectCompletion", "HitEffect", "HitEffectScale",
                                       "WeaponTypeSoundOverrideTag"};
    rows.clear();
    if (!db.rows("ArtDefine_UnitMemberCombatWeapons", extra_cols, rows, &e)) {
        err = "ArtDefine_UnitMemberCombatWeapons (4777 columns): " + e.what;
        return false;
    }
    for (auto& r : rows) {
        if (r.size() != extra_cols.size() || r[0].null || r[1].null) continue;
        const size_t k = has_sub_index ? 3 : 2;   // first extra column (IsDropped)
        const WeaponKey key(std::atoi(r[1].text.c_str()),
                            has_sub_index && !r[2].null ? std::atoi(r[2].text.c_str()) : 0);
        CombatWeapon& w = extra[std::make_pair(r[0].text, key)];
        w.dropped = truthy(r[k]);
        w.target_ground = truthy(r[k + 1]);
        w.speed = num(r[k + 2]);
        w.area_delay = num(r[k + 3]);
        w.wait_effect = truthy(r[k + 4]);
        w.effect = r[k + 5].null ? std::string() : r[k + 5].text;
        const float sc = num(r[k + 6]);
        w.effect_scale = sc > 0 ? sc : 0.0f;   // NULL, 0 or below: the striker's member scale (effects-formats.md 15.7.8)
        w.sound = r[k + 7].null ? std::string() : r[k + 7].text;
    }
    // 4783 (W33, C1): VisKillStrengthMin / Max, the figures one landing strikes (combat-choreography.md 5.4 [C]); NULL or
    // below 0 is 0, as the EXE's reader clamps. A database without the two columns (the tests' hand-made tables) is not
    // an error: every weapon then strikes one figure per landing, the 4775 rule.
    rows.clear();
    const std::vector<std::string> vis_cols =
        has_sub_index
            ? std::vector<std::string>{"UnitMemberType", "Index", "SubIndex", "VisKillStrengthMin",
                                       "VisKillStrengthMax"}
            : std::vector<std::string>{"UnitMemberType", "Index", "VisKillStrengthMin", "VisKillStrengthMax"};
    if (db.rows("ArtDefine_UnitMemberCombatWeapons", vis_cols, rows, &e)) {
        if (info) info->vis_kill_columns = true;
        for (auto& r : rows) {
            if (r.size() != vis_cols.size() || r[0].null || r[1].null) continue;
            const size_t k = has_sub_index ? 3 : 2;
            const WeaponKey key(std::atoi(r[1].text.c_str()),
                                has_sub_index && !r[2].null ? std::atoi(r[2].text.c_str()) : 0);
            CombatWeapon& w = extra[std::make_pair(r[0].text, key)];
            w.vis_kill_min = num(r[k]);
            w.vis_kill_max = num(r[k + 1]);
        }
    }
    // 6xxx (SP64 gap audit): ID, the projectile/effect asset name of the row (the EXE's m_iId is the CRC of this
    // string, or the SubIndex when empty). Read on its own so that the hand-made tables without the column keep
    // loading; the EXE's row pick (0x00636340: exact ID, else "PROJECTILE", else SubIndex 0) uses it.
    rows.clear();
    const std::vector<std::string> id_cols =
        has_sub_index ? std::vector<std::string>{"UnitMemberType", "Index", "SubIndex", "ID"}
                      : std::vector<std::string>{"UnitMemberType", "Index", "ID"};
    if (db.rows("ArtDefine_UnitMemberCombatWeapons", id_cols, rows, &e)) {
        for (auto& r : rows) {
            if (r.size() != id_cols.size() || r[0].null || r[1].null) continue;
            const size_t k = has_sub_index ? 3 : 2;
            const WeaponKey key(std::atoi(r[1].text.c_str()),
                                has_sub_index && !r[2].null ? std::atoi(r[2].text.c_str()) : 0);
            CombatWeapon& w = extra[std::make_pair(r[0].text, key)];
            w.id = r[k].null ? std::string() : r[k].text;
        }
    }
    for (auto& kv : weapons) {
        CombatArtRow& row = out[kv.first];
        for (auto& w : kv.second) {
            CombatWeapon cw;
            const int index = w.first.first;
            cw.vs_city = index >= 1 && w.second == "FLAMING_ARROW";
            cw.projectile = cw.vs_city || (index == 0 && row.ranged);
            auto x = extra.find(std::make_pair(kv.first, w.first));
            if (x != extra.end()) {
                const CombatWeapon& e4 = x->second;
                cw.dropped = e4.dropped;
                cw.target_ground = e4.target_ground;
                cw.speed = e4.speed;
                cw.area_delay = e4.area_delay;
                cw.wait_effect = e4.wait_effect;
                cw.effect = e4.effect;
                cw.effect_scale = e4.effect_scale;
                cw.sound = e4.sound;
                cw.vis_kill_min = e4.vis_kill_min;
                cw.vis_kill_max = e4.vis_kill_max;
                cw.id = e4.id;
                if (cw.dropped) cw.projectile = true;   // a bomb is a projectile (0321 13.5)
            }
            cw.tag = w.second;                            // 6xxx: the raw WeaponTypeTag (an Effect's $(WEAPON))
            if (cw.sound.empty()) cw.sound = w.second;   // WeaponTypeTag when no override
            cw.one_shot = row.collision;                 // M6: the member's HasCollisionAttack
            row.weapons.push_back(cw);
        }
    }
    // 6xxx: a table written before the flag columns keeps the rule before HasRefaceAfterCombat (every member refaces);
    // this runs after the weapon loop so that members known only from their weapons rows get it too.
    if (flag_columns_absent)
        for (auto& kv : out) kv.second.reface_after_combat = true;
    return true;
}

}}  // namespace c5r::unitanim
