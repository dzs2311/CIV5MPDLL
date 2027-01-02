// render/tests/unitanim/test_combat_flags.cpp - 6xxx (SP64 gap audit): the ArtDefine_UnitMemberCombats flags the loader
// used to leave unread. Positive: a database with the columns gives each CombatArtRow its value. Negative: a database
// without them (a hand-made table, an older mod) still loads, with the EXE's construction defaults (false).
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
        if (table == "ArtDefine_UnitMemberCombats") {
            static const std::map<std::string, std::string> vals = {
                {"UnitMemberType", "M"}, {"EnableActions", "Idle Attack Death"}, {"RushAttackFormation", ""},
                {"LastToDie", "0"}, {"HasShortRangedAttack", "1"}, {"HasLongRangedAttack", "0"},
                {"HasLeftRightAttack", "1"}, {"HasStationaryMelee", "1"}, {"HasStationaryRangedAttack", "0"},
                {"HasIndependentWeaponFacing", "1"}, {"HasRefaceAfterCombat", "1"}, {"HasOpponentTracking", "1"},
                {"OnlyTurnInMovementActions", "1"}, {"MoveRadius", "3.5"}, {"AttackRadius", "8"},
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
        if (table == "ArtDefine_UnitMemberCombatWeapons" && cols.size() == 3 && cols[2] == "WeaponTypeTag") {
            c5m::DbRow r(3);
            r[0].null = r[1].null = r[2].null = false;
            r[0].text = "M";
            r[1].text = "0";
            r[2].text = "ARROW";
            out.push_back(r);
        }
        return true;   // the other weapon queries: no rows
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
    CHECK(m.stationary_melee);
    CHECK(!m.stationary_ranged);
    CHECK(m.independent_weapon_facing);
    CHECK(m.reface_after_combat);
    CHECK(m.opponent_tracking);
    CHECK(m.only_turn_in_movement);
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
    CHECK(!m.reface_after_combat);
    CHECK(!m.opponent_tracking);
    CHECK(!m.only_turn_in_movement);
}

C5R_TEST_MAIN
