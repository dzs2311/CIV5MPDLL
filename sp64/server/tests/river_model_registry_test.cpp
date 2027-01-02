#include "../src/render/landmarks/srv_river_models.h"
#include "../src/render/landmarks/srv_river_model_table.h"
#include <fstream>
#include <sstream>
#include <cassert>
#include <cstdio>
#include <map>

struct Library {
    struct File {
        bool ok;
        struct { std::vector<int> parts; } layout;
    };
    std::vector<File> models{{true,{{1}}},{false,{}},{true,{{1,2}}},{true,{{1}}}};
    std::map<std::string,int> ids{{"private",0},{"broken",1},{"multi",2},{"anchor",3}};
    int fileIndex(const std::string& name,float scale) const {
        assert(scale==1.f);
        return ids.count(name) ? ids.at(name) : -1;
    }
    const std::vector<File>& files() const { return models; }
};
int main(int argc,char** argv) {
    struct Cell { bool null; std::string text; };
    std::vector<std::vector<Cell>> rows;
    RiverModelTable table;
    RiverModelTable::Names anchors;
    assert(!table.load(rows,anchors));
    if(argc>1) {
        std::ifstream stream(argv[1]);
        std::string line;
        while(std::getline(stream,line)) {
            std::istringstream fields(line);
            std::string field;
            rows.emplace_back();
            auto& row=rows.back();
            while(std::getline(fields,field,'\t')) row.push_back({false,field});
            assert(row.size()==10);
            if(row[6].text=="1") {
                auto name=row[2].text;
                for(auto& c:name) if(c>='A' && c<='Z') c+=32;
                anchors.insert(name);
            }
        }
        assert(anchors.size()==43 && table.load(rows,anchors));
        assert(table.file("dam",0)=="spgr_dam0.gr2");
        assert(table.guardKey(table.groups.at("guard").at(19))=="spgr_guardibendwork.gr2");
        for(auto& row:rows) if(row[0].text=="guard" && row[1].text=="19") {
            row[2].text="Custom.gr2";
            assert(table.load(rows,anchors) && table.file("guard",19)=="custom.gr2");
            row[8].text="0";
            assert(table.load(rows,anchors) && table.file("guard",19).empty());
            row[1].text="99";
            assert(!table.load(rows,anchors));
            break;
        }
    }
    Library lib;
    RiverModelRegistry registry;
    std::vector<std::string> extras;
    std::unordered_set<std::string> shadow{"anchor"};
    registry.add("anchor","existing",extras,true);
    registry.add("private","new-type",extras);
    registry.add("private","duplicate",extras);
    assert(extras.size()==1 && extras.front()=="private");
    for(auto name:{"broken","multi","missing"}) registry.add(name,"bad",extras);
    int errors=0;
    registry.resolve(lib,shadow,[&](const char* kind,const char*) {
        assert(std::string(kind)=="bad");
        ++errors;
    });
    assert(errors==3 && shadow.size()==2 && shadow.count("private"));
    assert(registry.index("private")==0 && registry.index("anchor")==3);
    assert(registry.needsBuffers(0) && registry.needsBuffers(3));
    assert(!registry.needsBuffers(1) && !registry.needsBuffers(2));
    assert(registry.index("missing")==-1 && registry.index("broken")==-1);
    registry.scenery(7);
    registry.scenery(-1);
    assert(registry.needsBuffers(7) && !registry.needsBuffers(-1) && shadow.size()==2);
    registry=RiverModelRegistry{};
    assert(!registry.needsBuffers(0) && !registry.needsBuffers(7));
    std::puts("river model registry: PASS");
}
