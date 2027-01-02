"""Exercise the actual CvPlot waterworks code against an axial hex map."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

plot = Path('CvGameCoreDLL_Expansion2/CvPlot.cpp').read_text(errors='replace')
source = r"""
#include <set>
#include <vector>
#include <map>
#include <string>
#include <cstring>
#include <cassert>
using namespace std;
using ImprovementTypes=int; using DirectionTypes=int; using BuildTypes=int;
using PlayerTypes=int; using TechTypes=int; using YieldTypes=int;
enum { NO_IMPROVEMENT=-1, NO_PLAYER=-1, NO_TECH=-1, NUM_DIRECTION_TYPES=6,
 YIELD_FOOD=0,YIELD_PRODUCTION,YIELD_GOLD,YIELD_CULTURE };
struct CvImprovementEntry {
 int role; const char* type;
 int GetRiverWaterwork()const{return role;}
 const char* GetType()const{return type;}
} info[]={{0,""},{1,"WHEEL"},{2,"CHANNEL"},{0,"IMPROVEMENT_FARM"},{0,"IMPROVEMENT_MINE"},
 {0,"IMPROVEMENT_PASTURE"},{0,"IMPROVEMENT_TRADING_POST"},{0,"IMPROVEMENT_LUMBERMILL"},{0,"IMPROVEMENT_PLANTATION"}};
struct CvBuildInfo { int imp; int getImprovement()const{return imp;} } builds[]={{1},{2}};
struct Data {
 CvImprovementEntry* getImprovementInfo(int i){return &info[i];}
 int getNumBuildInfos(){return 2;}
 CvBuildInfo* getBuildInfo(int i){return &builds[i];}
 int getInfoTypeForString(string n,bool){return n=="TECH_MACHINERY"?1:n=="TECH_CIVIL_SERVICE"?2:n=="TECH_ECONOMICS"?3:-1;}
} GC;
struct Team {
 set<int> techs;
 int getTeam(){return 0;}
 Team* GetTeamTechs(){return this;}
 bool HasTech(int i){return techs.count(i);}
} team;
#define GET_PLAYER(i) team
#define GET_TEAM(i) team
struct CvPlot {
 int x=0,y=0,imp=-1,progress=-1;
 bool river=false,damaged=false,hill=false;
 mutable bool m_waterSupplyKnown=false,m_waterSupplied=false,m_bWaterFlagsValid=false;
 mutable unsigned m_adjacentWaterworks=0;
 int getX()const{return x;} int getY()const{return y;}
 bool isWater()const{return false;} bool isFlatlands()const{return !hill;}
 bool isImpassable()const{return false;} bool isMountain()const{return false;}
 bool isGreatRiverWater()const{return river;}
 bool IsImprovementPillaged()const{return damaged;}
 int getImprovementType()const{return imp;}
 int getBuildProgress(int i)const{return i==progress;}
 bool getAnyBuildProgress()const{return progress>=0;}
 bool waterworkSupplied()const;
 void refreshWaterworks();
 int waterworksBonus(int,int,int,bool)const;
 void dirtyWaterFlags(){m_bWaterFlagsValid=false;}
 void updateWaterFlags()const;
 void updateYield(){updateWaterFlags();}
 void place(int id){imp=id;refreshWaterworks();}
 void pillage(bool v){damaged=v;refreshWaterworks();}
};
map<pair<int,int>,CvPlot> grid;
CvPlot& at(int x,int y=0){auto& p=grid[{x,y}];p.x=x;p.y=y;return p;}
CvPlot* plotDirection(int x,int y,int d){
 int dx[]={1,0,-1,-1,0,1},dy[]={0,1,1,0,-1,-1};
 auto it=grid.find({x+dx[d],y+dy[d]});return it==grid.end()?nullptr:&it->second;
}
"""
source += plot[plot.index('// Waterworks roles'):plot.index('bool CvPlot::isFreshWater(bool')]
source += plot[plot.index('void CvPlot::updateWaterFlags() const'):plot.index('m_bIsAdjacentToWater = bAdjacentToWater;')]
source += r"""
}
int main(){
 for(int x=-3;x<=8;x++)for(int y=-3;y<=3;y++)at(x,y);
 auto& w=at(0);w.river=true;
 assert(WaterSiteValid(w,1));assert(!WaterSiteValid(at(1),2));
 w.place(1);assert(WaterSiteValid(at(1),2));assert(!WaterSiteValid(w,2));
 at(1).hill=true;assert(!WaterSiteValid(at(1),2));at(1).hill=false;
 at(1).place(2);assert(!WaterSiteValid(at(0,1),2));
 assert(WaterSiteValid(at(2),2));at(2).place(2);
 assert(WaterSiteValid(at(2,1),2));at(2,1).progress=1;
 assert(!WaterSiteValid(at(3),2));at(2,1).progress=-1;
 assert(WaterSiteValid(at(3),2));at(3).place(2);at(4).place(2);
 assert(at(4).waterworkSupplied());assert(at(4,1).m_adjacentWaterworks==2);
 at(2).pillage(true);
 assert(!at(4).waterworkSupplied() && !at(4,1).m_adjacentWaterworks && at(1).waterworkSupplied());
 at(2).pillage(false);assert(at(4).waterworkSupplied());
 at(5).river=true;at(5).place(1);at(2).place(-1);
 assert(at(4).waterworkSupplied());at(5).pillage(true);assert(!at(4).waterworkSupplied());
 at(2).place(2);assert(at(4).waterworkSupplied());w.pillage(true);assert(!at(3).waterworkSupplied());
 w.pillage(false);
 auto& both=at(0,1);assert(both.m_adjacentWaterworks==3);
 assert(both.waterworksBonus(3,0,0,false)==1 && both.waterworksBonus(8,0,0,false)==1);
 assert(both.waterworksBonus(4,1,0,false)==0 && both.waterworksBonus(5,0,0,false)==0);
 assert(both.waterworksBonus(6,2,0,false)==0 && both.waterworksBonus(-1,1,0,true)==1);
 team.techs={1,2,3};
 assert(both.waterworksBonus(4,1,0,false)==1 && both.waterworksBonus(7,1,0,false)==1);
 assert(both.waterworksBonus(5,0,0,false)==1 && both.waterworksBonus(6,2,0,false)==1);
 assert(both.waterworksBonus(-1,1,0,true)==3 && both.waterworksBonus(-1,0,0,true)==1);
 for(int i=1;i<=3;i++)at(0,-i).river=true;
 assert(!WaterSiteValid(at(0,-2),1));assert(WaterSiteValid(at(0,-3),1));
 for(int i=0;i<6;i++){
  grid.clear();auto& center=at(0);
  for(int x=-1;x<=1;x++)for(int y=-1;y<=1;y++)at(x,y);
  auto* a=WaterNeighbor(center,i);auto* b=WaterNeighbor(center,(i+1)%6);
  a->river=true;a->place(1);assert(WaterSiteValid(center,2));
  b->progress=1;assert(!WaterSiteValid(center,2));b->progress=-1;
  b->place(2);assert(!WaterSiteValid(center,2));
 }
 grid.clear();
 for(int i=0;i<500;i++)at(i).imp=2;
 at(-1).river=true;at(-1).place(1);assert(at(499).waterworkSupplied());
 at(250).pillage(true);assert(!at(499).waterworkSupplied());
}
"""
with TemporaryDirectory() as folder:
    cpp = Path(folder)/'water.cpp'
    exe = cpp.with_suffix('.exe')
    cpp.write_text(source, encoding='utf8')
    subprocess.run(['g++','-std=c++17','-O1',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('Waterworks placement, triangle rotations, supply, fallback, adjacency and 500 tiles passed')
