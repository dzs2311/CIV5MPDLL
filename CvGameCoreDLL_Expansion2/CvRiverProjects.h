#pragma once
#include "../sp64/server/src/render/srv_canal_ports.h"
#include <algorithm>
#include <map>
#include <set>
#include <vector>

// Turn-local planning over known plots. No worker pointers, RNG or saved orders.
namespace RiverAI {
enum Role { Wheel=1, Channel=2, Canal=4 };
struct Tile {
    int adj[6]={-1,-1,-1,-1,-1,-1}; // east first, clockwise
    int city=-1, existing=0, pending=0, allowed=0;
    int wheelGain=0, channelGain=0, bothGain=0, freshGain=0;
    int fieldValue=0, wheelValue=0;
    bool source=false, live=false, damaged=false, sea=false, river=false;
};
typedef std::map<int,Tile> Board;
struct Project {
    int role=0, city=-1, score=0, cost=0, next=-1;
    bool ongoing=false;
    std::vector<int> path;
    std::set<int> served;
};
inline bool better(const Project& a,const Project& b) {
    if(a.ongoing!=b.ongoing) return a.ongoing;
    if(a.score!=b.score) return a.score>b.score;
    if(a.cost!=b.cost) return a.cost<b.cost;
    return a.path<b.path;
}
inline int limit(int stage,bool shipping) {
    return shipping ? (stage ? 1+2*stage : 0) : 4+2*stage;
}
inline int role(const Tile& t) { return t.existing|t.pending; }
inline bool has(const std::vector<int>& path,int id) {
    return std::find(path.begin(),path.end(),id)!=path.end();
}
inline bool triangle(const Board& b,int id,const std::vector<int>& path) {
    unsigned mask=0;
    const Tile& t=b.at(id);
    for(int i=0;i<6;++i) {
        int n=t.adj[i];
        if(n>=0 && ((role(b.at(n))&(Wheel|Channel)) || has(path,n))) mask|=1u<<i;
    }
    return (mask & ((mask<<1)|(mask>>5)))!=0;
}

// Price each beneficiary once, even if the proposed branch wraps around it.
// Production/food are worth two gold here. Civilian time and maintenance
// are charged even for empty intermediate tiles.
inline void assess(const Board& b, Project& p) {
    std::map<int,int> coverage;
    int value=0;
    for(size_t k=0;k<p.path.size();++k) {
        const Tile& t=b.at(p.path[k]);
        const bool wheel=!k && p.role==Wheel;
        value+=(wheel?t.wheelValue:t.fieldValue)-(wheel?3:2);
        for(int d=0;d<6;++d) if(t.adj[d]>=0)
            coverage[t.adj[d]]|=wheel?Wheel:Channel;
    }
    bool usefulEnd=false;
    for(const auto& entry:coverage) {
        int id=entry.first;
        const Tile& t=b.at(id);
        int gain=(entry.second==Wheel?t.wheelGain:entry.second==Channel?t.channelGain:t.bothGain);
        if(gain+t.freshGain<=0) continue;
        p.served.insert(id);
        value+=gain+t.freshGain;
        for(int d=0;d<6;++d) if(t.adj[d]==p.path.back()) usefulEnd=true;
    }
    p.cost=(int)p.path.size();
    if(p.served.size()>=2 && usefulEnd && value>0) p.score=100+value*10;
}

inline void irrigation(const Board& b,int depth,int budget,std::vector<Project>& plans) {
    // Measure distance from actual intakes, never from the last worker order.
    std::map<int,int> dist;
    std::vector<int> queue;
    std::set<int> suppliedCities;
    for(const auto& e:b) {
        const Tile& t=e.second;
        if(role(t)==Wheel) suppliedCities.insert(t.city);
        if(t.source) { dist[e.first]=0; queue.push_back(e.first); }
    }
    for(size_t i=0;i<queue.size();++i) {
        const int id=queue[i];
        if(dist[id]>=depth) continue;
        for(int n:b.at(id).adj) if(n>=0 && b.at(n).live && !dist.count(n)) {
            dist[n]=dist[id]+1; queue.push_back(n);
        }
    }
    std::map<int,Project> best;
    for(const auto& e:b) {
        const Tile& t=e.second;
        const bool newWheel=(t.allowed&Wheel) && (t.pending==Wheel || !suppliedCities.count(t.city));
        if(!newWheel && !dist.count(e.first)) continue;
        const int remaining=depth-(newWheel?0:dist[e.first]);
        if(!newWheel && remaining<=0) continue;
        Project start;
        start.role=newWheel?Wheel:Channel;
        start.city=t.city;
        if(newWheel) start.path.push_back(e.first);
        std::vector<std::pair<int,Project> > work(1,std::make_pair(e.first,start));
        std::set<int> visited;
        visited.insert(e.first);
        for(size_t j=0;j<work.size();++j) {
            const int id=work[j].first;
            Project p=work[j].second;
            if(!p.path.empty()) {
                p.next=p.path.front();
                p.ongoing=b.at(p.next).pending!=0;
                if(p.city>=0 && (int)p.path.size()<=budget) {
                    Project candidate=p;
                    assess(b,candidate);
                    if(candidate.score>0 && (!best.count(p.city) || better(candidate,best[p.city]))) best[p.city]=candidate;
                }
            }
            if((int)p.path.size()>=budget || (int)p.path.size()>=remaining+(newWheel?1:0)) continue;
            for(int n:b.at(id).adj) {
                if(n<0 || visited.count(n)) continue;
                const Tile& a=b.at(n);
                if(!(a.allowed&Channel) || triangle(b,n,p.path)) continue;
                visited.insert(n);
                Project next=p;
                if(next.path.empty() || next.city<0) next.city=a.city;
                next.path.push_back(n);
                work.push_back(std::make_pair(n,next));
            }
        }
    }
    for(const auto& e:best) plans.push_back(e.second);
}

inline bool water(const Tile& t) {return t.sea || t.river;}
inline int mouth(const Board& b,int id,int inside,int other=-1) {
    const Tile& t=b.at(id);
    std::array<spcanal::Link,6> links={};
    for(int d=0;d<6;++d) {
        int n=t.adj[d];
        if(n<0) continue;
        const Tile& a=b.at(n);
        links[d]=n==inside?spcanal::Canal:a.river?spcanal::River:a.sea?spcanal::Coast:spcanal::Closed;
    }
    const auto pair=spcanal::choose(links);
    const int a=t.adj[pair.a],c=t.adj[pair.b];
    if(a<0 || c<0 || (inside>=0 && a!=inside && c!=inside)) return -1;
    const int result=(inside>=0 ? (a==inside?c:a) : (other<0?a:c));
    return water(b.at(result)) ? result : -1;
}
inline bool shortcut(int oldSteps,int proposed) {
    return oldSteps-proposed>=6 && 10LL*proposed<=7LL*oldSteps;
}

// Evaluate whole shore-to-shore paths. Finished canals are part of the
// baseline shipping graph and never serve as free prefixes to new cuts.
template<class Demand>
void shipping(const Board& b,int depth,int budget,Demand& demand,std::vector<Project>& plans) {
    if(!depth || budget<2) return;
    Project best;
    int probes=0;
    for(const auto& e:b) {
        if(!(e.second.allowed&Canal)) continue;
        bool coast=false;
        for(int n:e.second.adj) if(n>=0 && water(b.at(n))) coast=true;
        if(!coast) continue;
        std::vector<std::vector<int> > paths(1,std::vector<int>(1,e.first));
        for(size_t j=0;j<paths.size();++j) {
            const std::vector<int> path=paths[j];
            int last=path.back(), prev=path.size()>1?path[path.size()-2]:-1;
            const Tile& t=b.at(last);
            int forced=-1, back=-1;
            bool invalid=false;
            for(int d=0;d<6;++d) {
                int n=t.adj[d];
                if(n<0) continue;
                if(n==prev) {back=d; continue;}
                if(has(path,n)) invalid=true;
                if(role(b.at(n))==Canal) {
                    if(forced>=0) invalid=true;
                    forced=n;
                }
            }
            if(invalid) continue;
            Project p; p.role=Canal; p.path=path;
            for(int id:path) {
                const Tile& a=b.at(id);
                if(a.city>=0 && p.city<0) p.city=a.city;
                if(role(a)==Canal) p.ongoing=true;
                if(!a.existing) {
                    p.cost+=2;
                    if(p.next<0) p.next=id;
                }
            }
            if(p.cost>budget) continue;
            const int start=mouth(b,path.front(),prev<0?-1:path[1]);
            if(prev>=0 && start<0) continue;
            const int end=mouth(b,last,prev,start);
            if(forced<0 && p.city>=0 && p.next>=0 && start>=0 && end>=0 && start!=end) {
                int benefit=demand(start,end,(int)path.size()+1);
                if(benefit>0) {
                    int turns=0;
                    for(size_t k=1;k+1<path.size();++k) {
                        const Tile& mid=b.at(path[k]);
                        for(int d=0;d<6;++d)
                            if(mid.adj[d]==path[k-1] && mid.adj[(d+3)%6]!=path[k+1]) ++turns;
                    }
                    p.score=benefit-10*(int)path.size()-turns;
                    if(p.score>0 && better(p,best)) best=p;
                }
            }
            if((int)path.size()>=depth || ++probes>24000) continue;
            for(int d=0;d<6;++d) {
                int n=t.adj[d];
                if(n<0 || n==prev || (forced>=0 && forced!=n)) continue;
                if(back>=0 && ((d+6-back)%6==1 || (back+6-d)%6==1)) continue;
                const Tile& a=b.at(n);
                if(!(a.allowed&Canal) || (p.next>=0 && a.existing)) continue;
                paths.push_back(path);
                paths.back().push_back(n);
            }
        }
    }
    if(best.score>0) plans.push_back(best);
}
}
