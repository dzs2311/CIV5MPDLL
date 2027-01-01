from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
p=Path('CvGameCoreDLL_Expansion2')
plot=(p/'CvPlot.cpp').read_text(errors='replace')
money=(p/'CvTreasury.cpp').read_text(errors='replace')
src=r"""
#include <vector>
#include <map>
#include <algorithm>
#include <cassert>
#include <climits>
#include <cstdlib>
using namespace std;
#define MOD_API_TRADEROUTES 1
using RouteTypes=int;using TechTypes=int;using PlayerTypes=int; using TeamTypes=int; using DirectionTypes=int; using ImprovementTypes=int; using BuildTypes=int; using uint=unsigned;
enum {NO_TEAM=-1,NO_TECH=-1,ROUTE_ROAD=1,NO_ROUTE=-1,NO_PLAYER=-1,NO_IMPROVEMENT=-1,NO_BUILD=-1,NUM_DIRECTION_TYPES=6,DOMAIN_LAND=0,DOMAIN_SEA=1,ROUTE_RAILROAD=2};
using CvPlotsVector=vector<int>;
struct Step{int m_iX,m_iY;};using TradeConnectionPlotList=vector<Step>;
struct TradeConnection{int m_eDomain; TradeConnectionPlotList m_aPlotList;int m_iCircuitsCompleted=0,m_iCircuitsToComplete=3;bool m_bTradeUnitRecalled=false;};
struct CvGameTrade{vector<TradeConnection> m_aTradeConnections;bool IsTradeRouteIndexEmpty(int){return false;}} trade;
struct CvImprovementEntry {int i,route=-1;
 int defense=-1,bank=-1,roadGold=-1,capitalGold=-1,landGold=-1,seaGold=1,cap=-1,percent=-1;
 int GetRiverCrossingDefense()const{return defense>=0?defense:IsRiverBridgeMilitary()?25:0;}
 int GetRiverBankDefense()const{return bank>=0?bank:IsRiverBridgeMilitary()?10:0;}
 int GetRiverRoadGold()const{return roadGold>=0?roadGold:i?1:0;}
 int GetRiverCapitalGold()const{return capitalGold>=0?capitalGold:i?2:0;}
 int GetRiverLandTradeGold()const{return landGold>=0?landGold:i?2:0;}
 int GetRiverSeaTradeGold()const{return seaGold;}
 int GetRiverGoldCap()const{return cap>=0?cap:2*GetRiverBridgeTier()+1;}
 int GetRiverGoldPercent()const{return percent>=0?percent:IsRiverBridgeMilitary()?50:100;}
 int GetRiverBridgeRoute()const{return route<0?(i>=5?2:1):route;}
 int GetRiverBridgeTier()const{return (i+1)/2;}
 bool IsRiverBridgeMilitary()const{return i>0&&i%2==0;}
 bool IsGreatRiverBridge()const{return i>0;}bool IsGreatRiverFerry()const{return i==0;}};
struct CvBuildInfo{int i;int getImprovement(){return i;}bool isRepair(){return i==-1;}};
int RiverBridgeTier(int i){return i<=0?0:(i%2?(i+1)/2:-i/2);}
struct CvPlot{
 int x=0,team=0,type=-1,road=-1,route=-1,started=-1;
 bool worked=false;bool isBeingWorked()const{return worked;}
 bool water=true,hit=false,enemy=false,visible=true,capital=false;
 int getX()const{return x;}int getY()const{return 0;}int getTeam()const{return team;}int getOwner()const{return team;}
 bool isCity()const{return false;}bool isOwned()const{return true;}bool isMountain()const{return false;}
 bool isNavalWater()const{return water;}bool isGreatRiverWater()const{return water;}bool isGreatRiverBank()const{return !water;}
 bool isEmbarkationWater()const{return water;}bool IsImprovementPillaged()const{return hit;}
 bool IsTradeRoute(int)const{return capital;}int networkRoute(int)const;bool IsRoutePillaged()const{return hit;}int getRouteType()const{return road;}
 int getImprovementType()const{return type;}bool hasGreatRiverBridge()const{return type>0&&!hit;}
 bool hasGreatRiverFerry()const{return type==0&&!hit;}int riverBridgeLevel()const;bool isMilitaryRiverBridge()const;
 int riverDefenseBonus(int)const;bool hasRiverRoadAccess()const;
 int benefit=0;int GetBuilderAIScratchPadValue()const{return benefit;}
 int GetBuilderAIScratchPadTurn()const{return 1;}int GetBuilderAIScratchPadPlayer()const{return 0;}
 int GetBuilderAIScratchPadRoute()const{return route;}bool isVisible(int)const{return visible;}
 bool isVisibleEnemyUnit(int)const{return enemy;}int getBuildProgress(int b)const{return b==started;}
 int plannedRiverCrossing(int,bool,const struct CvUnit*)const;
} sites[7];
CvPlot* plotDirection(int x,int,int d){return sites+(x==0?d+1:(x==1&&d==5?6:0));}
CvPlot* plotXYWithRangeCheck(int,int,int,int,int){return sites+1;}
struct Player{
 bool railTech=false;Player* GetTeamTechs(){return this;}bool HasTech(int){return railTech;}
 CvPlotsVector owned={0,-1};const CvPlotsVector& GetPlots(){return owned;}
 bool isAlive(){return true;}bool isBarbarian(){return false;}int GetID(){return 0;}int getTeam(){return 0;}
 bool isAtWar(int){return false;}bool canBuild(const CvPlot* p,int b){
 int old=RiverBridgeTier(p->type),t=RiverBridgeTier(b);
 return b==9?p->hit:!old||t==-old||(old*t>0&&abs(t)>abs(old));}
} player;
#define GET_PLAYER(x) player
#define GET_TEAM(x) player
struct CvUnit{const CvPlot* plot()const{return sites+1;}bool isEmbarked()const{return false;}
 const CvUnit& getUnitInfo()const{return *this;}bool GetBuilds(int)const{return true;}
 bool IsPromotionBuilds(int)const{return false;}bool canBuild(const CvPlot*p,int b)const{return player.canBuild(p,b);}};
struct Context{ int getDefineINT(const char*,bool){return 10;}
 int getInfoTypeForString(const char*){return 7;}
 Context& getGame(){return *this;}Context& getMap(){return *this;}int getGameTurn(){return 1;}
 CvPlot* plotByIndex(int x){return sites+x;}int plotNum(int x,int){return x;}
 CvGameTrade* GetGameTrade(){return &trade;}
 int getNumBuildInfos(){return 10;}CvBuildInfo* getBuildInfo(int i){static CvBuildInfo b;b.i=i==9?-1:i;return &b;}
 CvImprovementEntry* getImprovementInfo(int i){static CvImprovementEntry inf[9];inf[i].i=i;return &inf[i];}
} GC;
struct CvTreasury{Player*m_pPlayer=&player;int GetRiverCrossingGoldTimes100(int = -1, ImprovementTypes = NO_IMPROVEMENT) const;};
"""
src+=plot[plot.index('BuildTypes CvPlot::plannedRiverCrossing'):plot.index('bool CvPlot::hasGreatRiverBridge()')]
src+=plot[plot.index('int CvPlot::riverBridgeLevel'):plot.index('int CvPlot::getExtraMovePathCost')]
src+=money[money.rindex('namespace',0,money.index('struct RiverTraffic')):money.index('/// Connection revenue')]
builder=(p/'CvBuilderTaskingAI.cpp').read_text(errors='replace')
start=builder.index('if(buildingBridge)')
end=builder.index('m_aDirectives.push_back(order, CorrectWeight(weight))', start)
src+='int score(CvPlot* pPlot,bool buildingBridge,bool planned,bool gap,int weight){'+builder[start:end]+'return weight;}\n'
src+=r"""
int main(){
 CvUnit w;CvTreasury t;auto gold=[&](){return t.GetRiverCrossingGoldTimes100();};
 auto& p=sites[0];for(int i=1;i<7;++i){sites[i].x=i;sites[i].water=false;}
 auto plan=[&](){return p.plannedRiverCrossing(0,true,&w);};
 p.type=0;assert(p.networkRoute(0)==NO_ROUTE);
 p.type=5;assert(p.networkRoute(0)==ROUTE_ROAD);
 player.railTech=true;assert(p.networkRoute(0)==ROUTE_RAILROAD);
 GC.getImprovementInfo(5)->route=1;assert(p.networkRoute(0)==ROUTE_ROAD);
 GC.getImprovementInfo(5)->route=-1;
 p.type=1;GC.getImprovementInfo(1)->route=2;assert(p.networkRoute(0)==ROUTE_RAILROAD);
 p.hit=true;assert(p.networkRoute(0)==NO_ROUTE);
 p.hit=false;p.type=-1;GC.getImprovementInfo(1)->route=-1;player.railTech=false;
 auto ferry=[&](){return p.plannedRiverCrossing(0,false,&w);};
 assert(ferry()==-1&&!p.hasRiverRoadAccess());
 sites[1].road=1;assert(ferry()==-1);
 sites[4].worked=true;assert(ferry()==0&&!p.hasRiverRoadAccess());
 sites[4].team=1;assert(ferry()==-1);sites[4].team=0;
 sites[4].road=1;p.type=0;assert(p.hasRiverRoadAccess()&&plan()==1);
 assert(score(&p,true,false,true,100)==1000);
 assert(score(&p,false,true,true,100)==100);
 p.benefit=32767;assert(score(&p,true,true,false,20000)==0x7FFFFF);
 assert(score(&p,true,false,false,100)==1000);
 p.type=-1;assert(score(&p,true,false,true,100)==100);
 p.benefit=200;assert(score(&p,true,true,false,100)==20000);
 sites[4].worked=false;sites[1].road=sites[4].road=p.type=-1;
 assert(plan()==1);sites[1].enemy=true;assert(plan()==2);
 sites[1].visible=false;assert(plan()==1);sites[1].visible=true;
 p.type=1;assert(plan()==2);p.type=2;assert(plan()==-1);sites[1].enemy=false;assert(plan()==-1);
 sites[1].road=2;assert(plan()==-1);sites[4].road=2;assert(plan()==6);
 GC.getImprovementInfo(2)->route=2;assert(plan()==-1);
 GC.getImprovementInfo(2)->route=-1;GC.getImprovementInfo(6)->route=1;assert(plan()==8);
 GC.getImprovementInfo(6)->route=-1;
 sites[4].team=1;assert(plan()==-1);sites[4].team=0;sites[1].road=sites[4].road=-1;
 p.route=2;assert(plan()==6);p.type=1;assert(plan()==5);p.hit=true;assert(plan()==9);p.hit=false;
 assert(gold()==0);sites[1].road=1;assert(gold()==0);sites[4].road=1;assert(gold()==100);
 p.capital=true;assert(gold()==300);
 trade.m_aTradeConnections.push_back({DOMAIN_LAND,{{0,0},{0,0}}});assert(gold()==300);
 p.type=7;assert(gold()==500);trade.m_aTradeConnections.push_back({DOMAIN_SEA,{{0,0}}});assert(gold()==600);
 assert(t.GetRiverCrossingGoldTimes100(0,8)==300 && gold()==600 && p.type==7);
 p.type=8;assert(gold()==300);trade.m_aTradeConnections[0].m_bTradeUnitRecalled=true;assert(gold()==200);
 trade.m_aTradeConnections[1].m_iCircuitsCompleted=3;assert(gold()==150);
 assert(p.riverDefenseBonus(0)==25&&p.riverDefenseBonus(1)==0&&sites[1].riverDefenseBonus(0)==10);
 p.hit=true;assert(!gold()&&!p.riverDefenseBonus(0)&&!sites[1].riverDefenseBonus(0));
 p.hit=false;p.type=0;assert(!gold());trade.m_aTradeConnections[1].m_iCircuitsCompleted=0;assert(gold()==100);
 trade.m_aTradeConnections.push_back({DOMAIN_SEA,{{0,0}}});assert(gold()==100);
 auto cfg=GC.getImprovementInfo(0);
 cfg->defense=12;cfg->bank=19;cfg->cap=30;cfg->roadGold=2;cfg->capitalGold=3;
 cfg->landGold=4;cfg->seaGold=5;cfg->percent=75;
 trade.m_aTradeConnections[0].m_bTradeUnitRecalled=false;
 assert(gold()==(2+3+4+5*2)*75);
 cfg->cap=5;assert(gold()==375);cfg->cap=0;assert(!gold());
 assert(p.riverDefenseBonus(0)==12);
 sites[6].water=true;sites[6].type=2;assert(sites[1].riverDefenseBonus(0)==19);
 cfg->bank=8;assert(sites[1].riverDefenseBonus(0)==10);
 sites[6].hit=true;assert(sites[1].riverDefenseBonus(0)==8);
}
"""
with TemporaryDirectory() as d:
 f=Path(d)/'river.cpp'
 f.write_text(src,encoding='utf8')
 exe=f.with_suffix('.exe')
 subprocess.run(['g++','-std=c++17',str(f),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
print('Crossing AI, defense and revenue passed')