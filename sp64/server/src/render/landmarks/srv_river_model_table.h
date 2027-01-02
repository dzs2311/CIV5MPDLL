#pragma once
#include <algorithm>
#include <climits>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

// Compile the database rows once at scene load. Keep database ownership
// separate from private GPU meshes and shared vanilla scenery.
struct RiverModelTable {
    struct Entry {
        std::string name, variant, state;
        int era=-1;
        bool anchor=false, shared=false, preload=true, shadow=true;
    };
    std::map<std::string,std::map<int,Entry>> groups;
    using Names=std::unordered_set<std::string>;

    static bool number(const std::string& value,int& n) {
        if(value=="-1") { n=-1; return true; }
        if(value.empty()) return false;
        n=0;
        for(char c:value) {
            if(c<'0' || c>'9' || n>(INT_MAX-(c-'0'))/10) return false;
            n=n*10+(c-'0');
        }
        return true;
    }

    template<class Rows>
    bool load(const Rows& rows,const Names& anchors) {
        groups.clear();
        Names found;
        for(const auto& row:rows) {
            if(row.size()!=10) return false;
            for(const auto& v:row) if(v.null) return false;
            Entry e;
            const auto& role=row[0].text;
            int slot;
            if(role.empty() || !number(row[1].text,slot) || slot<0 || !number(row[4].text,e.era)) return false;
            e.name=row[2].text;
            for(auto& c:e.name) if(c>='A' && c<='Z') c=char(c-'A'+'a');
            if(e.name.size()<5 || e.name.substr(e.name.size()-4)!=".gr2" ||
               e.name.find_first_of("/\\:")!=std::string::npos) return false;
            e.variant=row[3].text;
            e.state=row[5].text;
            for(int i=6;i<10;++i) if(row[i].text!="0" && row[i].text!="1") return false;
            e.anchor=row[6].text=="1";
            e.shared=row[7].text=="1";
            e.preload=row[8].text=="1";
            e.shadow=row[9].text=="1";
            if(e.anchor!=bool(anchors.count(e.name)) || (e.anchor && (!e.preload || e.shared)) ||
               (e.shared && e.shadow) || !groups[role].emplace(slot,e).second) return false;
            if(e.anchor) found.insert(e.name);
        }
        if(found!=anchors || found.empty()) return false;
        for(const auto& group:std::map<std::string,int>{{"dock",4},{"boat",4},{"shore",4},
            {"fish",3},{"crop",3},{"dam",14},{"canal",22},{"aqueduct",29},{"guard",30}}) {
            auto it=groups.find(group.first);
            if(it==groups.end()) return false;
            for(int i=0;i<group.second;++i) if(!it->second.count(i)) return false;
        }
        return true;
    }

    std::string file(const std::string& role,int slot) const {
        const auto& entry=groups.at(role).at(slot);
        return entry.preload ? entry.name : std::string{};
    }

    std::string guardKey(const Entry& e) const {
        if((e.era!=0 && e.era!=1) || (e.state!="normal" && e.state!="work" && e.state!="ruin"))
            return {};
        return std::string("spgr_guard")+(e.era?"i":"a")+e.variant+
               (e.state=="normal"?"":e.state)+".gr2";
    }
};
