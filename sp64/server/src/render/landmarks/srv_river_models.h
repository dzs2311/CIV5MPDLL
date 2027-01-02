#pragma once
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// One model-library load per scene. Register before loading, resolve afterwards.
// Private meshes need GPU buffers and facility shadows, but no EXE draw key.
class RiverModelRegistry {
    struct Request { std::string name, category; };
    std::vector<Request> requests;
    std::unordered_map<std::string,int> indices;
    std::unordered_set<int> resources;
public:
    void add(const std::string& name, const char* category,
             std::vector<std::string>& extras, bool alreadyInCatalogue=false) {
        if(!indices.emplace(name,-1).second) return;
        requests.push_back({name,category});
        if(!alreadyInCatalogue) extras.push_back(name);
    }

    template<class Library, class Report>
    void resolve(Library& lib, std::unordered_set<std::string>& facilities, Report report) {
        for(const auto& req:requests) {
            const int f=lib.fileIndex(req.name,1.f);
            if(f<0 || size_t(f)>=lib.files().size() || !lib.files()[f].ok ||
               lib.files()[f].layout.parts.size()!=1) {
                report(req.category.c_str(),req.name.c_str());
                continue;
            }
            indices.at(req.name)=f;
            resources.insert(f);
            facilities.insert(req.name);
        }
    }

    int index(const std::string& name) const {
        auto i=indices.find(name);
        return i==indices.end() ? -1 : i->second;
    }

    // Shared scenery keeps its original class and shadow ownership.
    void scenery(int file) { if(file>=0) resources.insert(file); }
    bool needsBuffers(int file) const { return resources.count(file)!=0; }
};
