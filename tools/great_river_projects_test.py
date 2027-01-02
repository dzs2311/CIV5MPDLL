"""Compile the production network planner and test deterministic hex scenarios."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
ai=Path('CvGameCoreDLL_Expansion2/CvBuilderTaskingAI.cpp').read_text(errors='replace')
demand=ai[ai.index('struct ShippingDemand'):ai.index('void priceIrrigation(')]
src=r"""
#include "CvGameCoreDLL_Expansion2/CvRiverProjects.h"
#include <cassert>
#include <iostream>
using namespace RiverAI;
using std::vector;
using TeamTypes=int;
const int NO_TEAM=-1;
struct MockTeam {bool IsAllowsOpenBordersToTeam(int)const{return false;}} mockTeam;
#define GET_TEAM(t) mockTeam
struct CvPlot {
 int index,team=0;
 bool lake=false,known=true;
 CvPlot* neighbor[6]={};
 int GetPlotIndex()const{return index;}
 int getTeam()const{return team;}
 bool isRevealed(int)const{return known;}
 bool isVisible(int)const{return known;}
 bool isImpassable()const{return false;}
 bool isNavalWater()const{return true;}
 bool isWater()const{return true;}
 bool isLake()const{return lake;}
 bool canalOpen()const{return false;}
 bool canalEdge(const CvPlot&)const{return true;}
};
struct MockGC {
 CvPlot tiles[8];
 MockGC(){for(int i=0;i<8;++i)tiles[i].index=i;}
 MockGC& getMap(){return *this;}
 CvPlot* plotByIndex(int n){return &tiles[n];}
} GC;
CvPlot* riverAdjacent(CvPlot* p,int d){return p->neighbor[d];}
""" + demand + r"""
void edge(Board& b,int a,int d,int c) {
 b[a].adj[d]=c;
 b[c].adj[(d+3)%6]=a;
}
Board strip(int n,int build) {
 Board b;
 for(int i=1;i<=n;++i) {edge(b,i-1,0,i);b[i].city=1;b[i].allowed=build;}
 edge(b,n,0,n+1);
 return b;
}
struct Demand {
 int old=24;bool ports=true;
 int operator()(int a,int b,int cost) {
  if(!ports || a==b || !shortcut(old,cost))return 0;
  return 200;
 }
};
vector<Project> ships(const Board& b,int length,int budget=99,int old=24,bool ports=true) {
 Demand d;d.old=old;d.ports=ports;
 vector<Project> plans;shipping(b,length,budget,d,plans);return plans;
}
vector<Project> fields(const Board& b,int length,int budget=99) {
 vector<Project> plans;irrigation(b,length,budget,plans);return plans;
}
int main() {
 CvPlot* lake=GC.plotByIndex(0);lake->lake=true;
 CvPlot* sea=GC.plotByIndex(1);
 ShippingDemand empty(0);empty.seed(lake,0,0);
 assert(!empty(0,1,2));
 empty.trapped.insert(0);
 assert(empty(0,1,2)>0 && empty(1,0,2)>0);
 sea->known=false;assert(!empty(0,1,2));sea->known=true;
 sea->team=1;assert(!empty(0,1,2));sea->team=0;
 ShippingDemand ports(0);ports.seed(lake,0,0);ports.seed(sea,1,0);
 assert(ports(0,1,2)>0);
 lake->neighbor[0]=sea;sea->neighbor[3]=lake;
 ShippingDemand parallel(0);parallel.seed(lake,0,0);parallel.seed(sea,1,0);
 assert(!parallel(0,1,2));
 ShippingDemand limited(0);limited.seed(lake,0,0);limited.seed(sea,1,0);limited.remaining=0;
 assert(!limited(0,1,2));
 for(int stage=0;stage<4;stage++) {
  int c=limit(stage,true),w=limit(stage,false);
  assert(w==4+2*stage && c==(stage?1+2*stage:0));
  for(int n=1;n<=11;n++) {
   Board b=strip(n,Canal);b[0].sea=true;b[n+1].river=true;
   assert(ships(b,c).size()==size_t(n<=c));
   assert(ships(b,c,2*n-1).empty());
   assert(ships(b,c,99,24,false).empty());
   assert(ships(b,c,99,n+6).empty());
   if(n>=2){
    b[1].existing=Canal;
    auto plans=ships(b,c);
    assert(plans.size()==size_t(n<=c));
    if(n<=c)assert(plans[0].next==2 && plans[0].cost==2*(n-1));
   }
   Board a=strip(n,Channel);a[0].source=true;a[0].existing=Wheel;
   for(int i=1;i<=n;i++) a[i].fieldValue=2;
   edge(a,n,1,80);edge(a,n,2,81);
   a[80].channelGain=2;
   assert(fields(a,w).empty());
   a[81].channelGain=2;
   auto plans=fields(a,w);
   assert(plans.size()==size_t(n<=w));
   if(n<=w) assert(plans[0].next==1 && plans[0].cost==n);
   if(n>1){
    a[1].existing=Channel;a[1].live=true;a[1].allowed=0;
    plans=fields(a,w);
    assert(plans.size()==size_t(n<=w));
    if(n<=w)assert(plans[0].next==2);
    a[1].live=false;
    assert(fields(a,w).empty());
   }
  }
 }
 assert(shortcut(20,14) && !shortcut(21,15) && !shortcut(10,5));
 Board b=strip(3,Canal);b[0].sea=b[4].sea=true;
 b[2].allowed=0;assert(ships(b,3).empty());
 b[2].allowed=Canal;
 edge(b,2,1,8);b[8].pending=Canal;
 assert(ships(b,3).empty());
 Board fork=strip(2,Channel);
 fork[0].existing=Wheel;fork[0].source=true;
 fork[1].existing=Channel;fork[1].live=true;fork[1].allowed=0;
 edge(fork,1,1,30);fork[30].allowed=Channel;fork[30].city=1;
 edge(fork,30,3,31);edge(fork,30,2,32);
 fork[31].channelGain=fork[32].channelGain=2;
 auto branch=fields(fork,2);
 assert(branch.size()==1 && branch[0].next==30);
 assert(fields(fork,1).empty());
 fork[31].pending=Channel;
 edge(fork,1,2,31);
 assert(fields(fork,2).empty());
 Board single=strip(1,Canal);single[0].sea=single[2].sea=true;
 edge(single,1,1,3);single[3].sea=true;
 assert(mouth(single,1,-1)==2 && mouth(single,1,-1,2)==0);
 Board a=strip(2,Channel);a[0].allowed=Wheel;a[0].city=1;
 a[0].wheelValue=4;a[1].fieldValue=2;
 edge(a,1,1,10);edge(a,1,2,11);
 a[10].channelGain=a[11].channelGain=2;
 auto plans=fields(a,4);
 assert(plans.size()==1 && plans[0].role==Wheel && plans[0].next==0);
 a[20].existing=Wheel;a[20].city=1;
 assert(fields(a,4).empty());
 a.erase(20);
 a[11].channelGain=0;edge(a,0,1,11);a[11].bothGain=0;
 assert(fields(a,4).empty());
 a[11].pending=Channel;a[11].bothGain=2;
 assert(fields(a,4).empty());
 std::cout<<"AI projects: tech caps, partial routes, budgets, shortcuts, missing demand, damaged supply, branches and overlap passed\n";
}
"""
with TemporaryDirectory() as tmp:
    path=Path(tmp)/'plan.cpp'
    path.write_text(src)
    subprocess.run(['g++','-std=c++17','-I.','-O2',str(path),'-o',str(path.with_suffix('.exe'))],check=True)
    subprocess.run([str(path.with_suffix('.exe'))],check=True)
