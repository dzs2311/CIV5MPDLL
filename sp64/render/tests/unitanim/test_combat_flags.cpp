// render/tests/unitanim/test_combat_flags.cpp - 6xxx (SP64 gap audit): the ArtDefine_UnitMemberCombats flags the loader
// used to leave unread. Positive: a database with the columns gives each CombatArtRow its value. Negative: a database
// without them (a hand-made table, an older mod) still loads with the rule before the flags: every member refaces
// (HasRefaceAfterCombat treated as set), the other flags false.
#include <map>
#include <string>

#include "anim_testkit.h"
#include "c5r/unitanim/combat.h"

using namespace anim_test;

namespace {

class FlagTables : public c5m::TableSource {
public:
    bool hideFlags = false;   // a database without the flag columns
    bool rows(const std::string& table, const std::vector<std::string>& cols, std::vector<c5m::DbRow>& out,
              c5m::Error* err) override {
        out.clear();
        if (table == "SP64_UnitMemberBroadside" && !hideFlags) {
            c5m::DbRow r(2);
            r[0].null = r[1].null = false;
            r[0].text = "M";
            r[1].text = "RIGHT";
            out.push_back(r);
            return true;
        }
        if (table == "ArtDefine_UnitMemberCombats") {
            static const std::map<std::string, std::string> vals = {
                {"UnitMemberType", "M"}, {"EnableActions", "Idle Attack Death"}, {"RushAttackFormation", ""},
                {"LastToDie", "0"}, {"HasShortRangedAttack", "1"}, {"HasLongRangedAttack", "0"},
                {"HasLeftRightAttack", "1"}, {"HasStationaryMelee", "1"}, {"HasStationaryRangedAttack", "0"},
                {"HasIndependentWeaponFacing", "1"}, {"HasRefaceAfterCombat", "1"}, {"HasOpponentTracking", "1"},
                {"OnlyTurnInMovementActions", "1"}, {"MoveRadius", "3.5"}, {"AttackRadius", "8"},
                {"RangedAttackRadius", "265"},
                {"HasCollisionAttack", "0"}, {"AttackAltitude", "90"}, {"TurnFacingRateMin", "15"},
                {"TurnFacingRateMax", "20"}};
            if (hideFlags)
                for (const std::string& c : cols)
                    if (c == "HasLeftRightAttack" || c == "HasStationaryMelee" || c == "HasStationaryRangedAttack" ||
                        c == "HasIndependentWeaponFacing" || c == "HasRefaceAfterCombat" ||
                        c == "HasOpponentTracking" || c == "OnlyTurnInMovementActions") {
                        if (err) err->what = "no such column: " + c;
                        return false;
                    }
            c5m::DbRow r(cols.size());
            for (size_t i = 0; i < cols.size(); ++i) {
                auto it = vals.find(cols[i]);
                if (it != vals.end()) {
                    r[i].null = it->second.empty();
                    r[i].text = it->second;
                }
            }
            out.push_back(r);
            return true;
        }
        if (table == "ArtDefine_UnitMemberCombatWeapons" && cols.size() >= 2) {
            const std::map<std::string, std::string> vals = {
                {"UnitMemberType", "M"}, {"Index", "0"}, {"SubIndex", "0"}, {"WeaponTypeTag", "ARROW"},
                {"IsDropped", "0"}, {"TargetGround", "0"}, {"WaitForEffectCompletion", "0"}};
            c5m::DbRow r(cols.size());
            for (size_t c = 0; c < cols.size(); ++c) {
                auto v = vals.find(cols[c]);
                if (v != vals.end()) {
                    r[c].null = false;
                    r[c].text = v->second;
                }
            }
            out.push_back(r);
        }
        return true;   // the other weapon queries: no rows
    }
};

// 6xxx: a member whose Index 0 has two rows (SubIndex 0: the gun; SubIndex 1: the bomb) - the air members' shape.
class SubTables : public c5m::TableSource {
public:
    bool rows(const std::string& table, const std::vector<std::string>& cols, std::vector<c5m::DbRow>& out,
              c5m::Error* err) override {
        out.clear();
        if (table == "ArtDefine_UnitMemberCombats") {
            static const std::map<std::string, std::string> vals = {
                {"UnitMemberType", "F"}, {"EnableActions", "Idle Attack Bombard Death"},
                {"HasShortRangedAttack", "1"}, {"HasLongRangedAttack", "0"}, {"AttackRadius", "8"}};
            c5m::DbRow r(cols.size());
            for (size_t c = 0; c < cols.size(); ++c) {
                auto v = vals.find(cols[c]);
                if (v != vals.end()) {
                    r[c].null = false;
                    r[c].text = v->second;
                }
            }
            out.push_back(r);
            return true;
        }
        if (table == "ArtDefine_UnitMemberCombatWeapons") {
            static const std::vector<std::map<std::string, std::string>> rows = {
                {{"UnitMemberType", "F"}, {"Index", "0"}, {"SubIndex", "0"}, {"ID", ""}, {"WeaponTypeTag", "BULLETHC"},
                 {"IsDropped", "0"}, {"TargetGround", "0"}, {"VisKillStrengthMin", "1"}, {"VisKillStrengthMax", "1"},
                 {"WeaponTypeSoundOverrideTag", "BULLETHC"}},
                {{"UnitMemberType", "F"}, {"Index", "0"}, {"SubIndex", "1"}, {"ID", "PROJECTILE"},
                 {"WeaponTypeTag", "EXPLOSIVE"},
                 {"IsDropped", "1"}, {"TargetGround", "1"}, {"VisKillStrengthMin", "25"},
                 {"VisKillStrengthMax", "50"}, {"WeaponTypeSoundOverrideTag", "EXPLOSION200POUND"}}};
            for (const auto& vals : rows) {
                c5m::DbRow r(cols.size());
                for (size_t c = 0; c < cols.size(); ++c) {
                    auto v = vals.find(cols[c]);
                    if (v != vals.end()) {
                        r[c].null = false;
                        r[c].text = v->second;
                    }
                }
                out.push_back(r);
            }
        }
        return true;
    }
};

}  // namespace

C5R_TEST(combat_flags_load_from_the_database) {
    FlagTables db;
    CombatArtTables t;
    std::string err;
    CHECK(loadCombatTables(db, t, err));
    CHECK(err.empty());
    const CombatArtRow& m = t["M"];
    CHECK(m.ranged);
    CHECK(m.left_right);
    CHECK_EQ(m.fixed_broadside, -1);
    CHECK(m.stationary_melee);
    CHECK(!m.stationary_ranged);
    CHECK(m.independent_weapon_facing);
    CHECK(m.reface_after_combat);
    CHECK(m.opponent_tracking);
    CHECK(m.only_turn_in_movement);
    CHECK_NEAR(m.motion.ranged_attack_radius, 265.0, 1e-6);
}

C5R_TEST(a_database_without_the_flag_columns_keeps_the_defaults) {
    FlagTables db;
    db.hideFlags = true;
    CombatArtTables t;
    std::string err;
    CHECK(loadCombatTables(db, t, err));
    CHECK(err.empty());
    const CombatArtRow& m = t["M"];
    CHECK(m.ranged);   // the columns that were already read are unchanged
    CHECK(!m.left_right);
    CHECK(!m.stationary_melee);
    CHECK(!m.stationary_ranged);
    CHECK(!m.independent_weapon_facing);
    CHECK(m.reface_after_combat);   // 6xxx: a table without the column keeps the old reface-everyone rule
    CHECK(!m.opponent_tracking);
    CHECK(!m.only_turn_in_movement);
}

C5R_TEST(each_subindex_of_one_weapon_index_is_kept_in_order) {
    SubTables db;
    CombatArtTables t;
    std::string err;
    CombatTablesInfo info;
    CHECK(loadCombatTables(db, t, err, &info));
    CHECK(err.empty());
    CHECK(info.vis_kill_columns);
    const CombatArtRow& m = t["F"];
    CHECK_EQ(m.weapons.size(), 2u);   // before 6xxx the second row overwrote the first
    CHECK(m.weapons[0].sound == "BULLETHC" && !m.weapons[0].dropped && m.weapons[0].projectile);
    CHECK(m.weapons[0].id.empty());   // 6xxx: ID "" on the gun row
    CHECK_NEAR(m.weapons[0].vis_kill_min, 1.0, 1e-6);
    CHECK_NEAR(m.weapons[0].vis_kill_max, 1.0, 1e-6);
    CHECK(m.weapons[1].sound == "EXPLOSION200POUND" && m.weapons[1].dropped && m.weapons[1].projectile);
    CHECK(m.weapons[1].id == "PROJECTILE");   // 6xxx: the ID the EXE's 0x00636340 matches after the firing effect
    CHECK_NEAR(m.weapons[1].vis_kill_min, 25.0, 1e-6);
    CHECK_NEAR(m.weapons[1].vis_kill_max, 50.0, 1e-6);
    CHECK_NEAR(m.motion.ranged_attack_radius, 24.0, 1e-6);   // no RangedAttackRadius column: 3 x AttackRadius (8)
}

C5R_TEST_MAIN
