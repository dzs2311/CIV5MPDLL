#include "srv_river_houses.h"
#include <cstdio>

using namespace srvmodels::riverhouses;

int main()
{
    Houses houses;
    std::vector<ModelFile> files(4);
    files[0].gr2 = "spgr_ferry.gr2";
    houses.boats[0] = 1;
    houses.docks[0] = 2;
    Set& style = houses.styles[{3, 0}];
    style.file = 3;
    for (int i = 0; i < 4; ++i) {
        style.parts[i].push_back(0);
        style.scale[i] = 1;
    }
    unsigned errors = 0;
    for (unsigned count : {1u, 2u, 3u, 8u}) for (bool reverse : {false, true}) {
        ModelScene scene;
        Poses poses;
        for (unsigned i = 0; i < count; ++i) {
            float x = 100.f * (reverse ? count-i : i+1);
            poses[4*i] = {20.f, 3, 0};
            scene.rows.insert(scene.rows.end(), {{1,0,0,0},{0,1,0,0},{0,0,1,0},{x,100,2,1}});
        }
        for (unsigned target : {0u, 1u}) {
            DrawItem parent;
            parent.target = target;
            parent.tapDraw = 10 + target;
            parent.instanceCount = count;
            scene.items.push_back(parent);
            scene.items.push_back(parent); // two parts sharing the same poses
        }
        houses.append(scene, files, poses, std::vector<bool>(4, true));
        unsigned boats[2] = {};
        for (const auto& item : scene.items) {
            if (item.file != 1) continue;
            boats[item.target] += item.instanceCount;
            if (item.material != Material::Instanced || item.part != 0 ||
                item.tapDraw != 10 + item.target || item.instanceCount != 2) ++errors;
        }
        if (boats[0] != 2*count || boats[1] != 2*count) ++errors;
    }
    std::printf("ferry batch errors: %u\n", errors);
    return errors ? 1 : 0;
}
