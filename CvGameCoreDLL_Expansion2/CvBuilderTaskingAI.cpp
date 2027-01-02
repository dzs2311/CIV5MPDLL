/*	-------------------------------------------------------------------------------------------------------
	© 1991-2012 Take-Two Interactive Software and its subsidiaries.  Developed by Firaxis Games.  
	Sid Meier's Civilization V, Civ, Civilization, 2K Games, Firaxis Games, Take-Two Interactive Software 
	and their respective logos are all trademarks of Take-Two interactive Software, Inc.  
	All other marks and trademarks are the property of their respective owners.  
	All rights reserved. 
	------------------------------------------------------------------------------------------------------- */
#include "CvGameCoreDLLPCH.h"
#include "ICvDLLUserInterface.h"
#include "CvGameCoreUtils.h"
#include "CvBuilderTaskingAI.h"
#include "CvPlayer.h"
#include "CvTraitClasses.h"
#include "CvAStar.h"
#include "CvImprovementClasses.h"
#include "CvCityConnections.h"
#include "CvRiverProjects.h"
#include "CvGameCoreEnumSerialization.h" //toString(const YieldTypes& v)

// include after all other headers
#include "LintFree.h"

CvWeightedVector<BuilderDirective, 100, true> CvBuilderTaskingAI::m_aDirectives;
FStaticVector<int, SAFE_ESTIMATE_NUM_EXTRA_PLOTS, true, c_eCiv5GameplayDLL, 0> CvBuilderTaskingAI::m_aiNonTerritoryPlots; // plots that we need to evaluate that are outside of our territory

/// Constructor
CvBuilderTaskingAI::CvBuilderTaskingAI(void)
{
	Uninit();
}

/// Destructor
CvBuilderTaskingAI::~CvBuilderTaskingAI(void)
{
	Uninit();
}

/// Init
void CvBuilderTaskingAI::Init(CvPlayer* pPlayer)
{
	m_pPlayer = pPlayer;
	m_eRepairBuild = GetRepairBuild();
	m_eFalloutFeature = GetFalloutFeature();
	m_eFalloutRemove = GetFalloutRemove();

	m_aiNonTerritoryPlots.clear();
	m_bLogging = GC.getLogging() && GC.getAILogging() && GC.GetBuilderAILogging();
	m_iNumCities = -1;
	m_pTargetPlot = NULL;

	// special case code so the Dutch don't remove marshes
	m_bKeepMarshes = false;
	// special case code so Brazil doesn't remove jungle
	m_bKeepJungle = false;
	m_bKeepForest = false;
	m_vKeepAdjacentFeatures.clear();
	m_vKeepAdjacentFeatures.resize(GC.getNumFeatureInfos(), false);

	// Reverse lookup used by the plot evaluation. The builds are visited in index order and
	// only the first hit is stored, which is the build the old linear scans used to pick.
	m_aeBuildForImprovement.clear();
	m_aeBuildForImprovement.resize(GC.getNumImprovementInfos(), NO_BUILD);

	for(int i = 0; i < GC.getNumBuildInfos(); i++)
	{
		BuildTypes eBuild = (BuildTypes)i;
		CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
		if(!pkBuild)
		{
			continue;
		}
		
		ImprovementTypes eImprovement = (ImprovementTypes)pkBuild->getImprovement();
		if(eImprovement == NO_IMPROVEMENT)
		{
			continue;
		}

		if(eImprovement < (int)m_aeBuildForImprovement.size() && m_aeBuildForImprovement[eImprovement] == NO_BUILD)
		{
			m_aeBuildForImprovement[eImprovement] = eBuild;
		}

		CvImprovementEntry* pkImprovementInfo = GC.getImprovementInfo(eImprovement);
		if(pkImprovementInfo == NULL)
		{
			continue;
		}

		if(pkImprovementInfo->IsSpecificCivRequired())
		{
			CivilizationTypes eCiv = pkImprovementInfo->GetRequiredCivilization();
			if(eCiv == pPlayer->getCivilizationType())
			{
				if(pkImprovementInfo->GetFeatureMakesValid(FEATURE_MARSH) || pkImprovementInfo->GetFeaturesNeeded(FEATURE_MARSH))
				{
					m_bKeepMarshes = true;
				}
				if (pkImprovementInfo->GetFeatureMakesValid(FEATURE_JUNGLE) || pkImprovementInfo->GetFeaturesNeeded(FEATURE_JUNGLE))
				{
					m_bKeepJungle = true;
				}
				if (pkImprovementInfo->GetFeatureMakesValid(FEATURE_FOREST) || pkImprovementInfo->GetFeaturesNeeded(FEATURE_FOREST))
				{
					m_bKeepForest = true;
				}
			}
		}
	}
}

/// Uninit
void CvBuilderTaskingAI::Uninit(void)
{
	m_eRepairBuild = NO_BUILD;
	m_pPlayer = NULL;
	m_bLogging = false;
	m_iNumCities = -1;
	m_pTargetPlot = NULL;
	m_vKeepAdjacentFeatures.clear();
	m_aePlayerBuilds.clear();
	m_aeBuildForImprovement.clear();
	m_mPlotScores.clear();
	m_uiPlotScoreStamp = 0;
}

/// Serialization read
void CvBuilderTaskingAI::Read(FDataStream& kStream)
{
	// Version number to maintain backwards compatibility
	uint uiVersion;
	kStream >> uiVersion;
	MOD_SERIALIZE_INIT_READ(kStream);

	kStream >> m_eRepairBuild;

	uint uiNumSlots;

	// non-territory plots
	kStream >> uiNumSlots;
	m_aiNonTerritoryPlots.resize(uiNumSlots);

	for(uint ui = 0; ui < uiNumSlots; ui++)
	{
		kStream >> m_aiNonTerritoryPlots[ui];
	}

	kStream >> m_bKeepMarshes;
	if (uiVersion >= 2)
	{
		kStream >> m_bKeepJungle;
	}
	else
	{
		m_bKeepJungle = false;
	}
	kStream >> m_bKeepForest;
	kStream >> m_vKeepAdjacentFeatures;
	m_iNumCities = -1; //Force everyone to do an CvBuilderTaskingAI::Update() after loading
	m_pTargetPlot = NULL;		//Force everyone to recalculate current yields after loading.
	m_mPlotScores.clear();
	m_uiPlotScoreStamp = 0;
}

/// Serialization write
void CvBuilderTaskingAI::Write(FDataStream& kStream)
{
	// Current version number
	uint uiVersion = 2;
	kStream << uiVersion;
	MOD_SERIALIZE_INIT_WRITE(kStream);

	kStream << m_eRepairBuild;

	// non-territory plots
	kStream << static_cast<unsigned int>(m_aiNonTerritoryPlots.size());
	for(uint ui = 0; ui < m_aiNonTerritoryPlots.size(); ui++)
	{
		kStream << m_aiNonTerritoryPlots[ui];
	}

	kStream << m_bKeepMarshes;
	kStream << m_bKeepJungle;
	kStream << m_bKeepForest;
	kStream << m_vKeepAdjacentFeatures;
}

/// Update
void CvBuilderTaskingAI::Update(void)
{
	UpdateRoutePlots();
	m_iNumCities = m_pPlayer->getNumCities();
	m_riverPlanTurn = -1;
	m_riverProjects.clear();

	// The cached plot scores are only valid within one turn: the city strategies, the
	// policies, the golden age state and so on also feed them.
	m_mPlotScores.clear();
	m_uiPlotScoreStamp = CvPlot::GetYieldStamp();

	// x64: the plot independent pre-filter is written out inline instead of calling
	// CvPlayer::canBuild(NULL, ...), whose NULL-plot path corrupted memory in the x64 build
	// (the citizen AI then crashed on a garbage CvBuildingEntry*). Same set of builds:
	// the tech prerequisite is usable and the obsolete tech is not owned.
	m_aePlayerBuilds.clear();
	for(int iBuild = 0; iBuild < GC.getNumBuildInfos(); iBuild++)
	{
		BuildTypes eBuild = (BuildTypes)iBuild;
		CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
		if(pkBuild == NULL)
		{
			continue;
		}

		const TechTypes ePrereq = (TechTypes)pkBuild->getTechPrereq();
		if(ePrereq != NO_TECH && !GET_TEAM(m_pPlayer->getTeam()).GetTeamTechs()->HasTech(ePrereq))
		{
			continue;
		}

		const TechTypes eObsolete = (TechTypes)pkBuild->getTechObsolete();
		if(eObsolete != NO_TECH && GET_TEAM(m_pPlayer->getTeam()).GetTeamTechs()->HasTech(eObsolete))
		{
			continue;
		}

		m_aePlayerBuilds.push_back(eBuild);
	}

	int iLoop;
	CvCity* pCity;
	for(pCity = m_pPlayer->firstCity(&iLoop); pCity != NULL; pCity = m_pPlayer->nextCity(&iLoop))
	{
		pCity->GetCityStrategyAI()->UpdateBestYields();
	}

	if(m_bLogging)
	{
		bool bShowOutput = m_pPlayer->isHuman();

		if(m_pPlayer->IsEmpireUnhappy())
		{
			CvString str = "// Empire Unhappy! //";
			LogInfo(str, m_pPlayer, bShowOutput);
		}

		// show crisis states
		CvCity* pLoopCity;
		for(pLoopCity = m_pPlayer->firstCity(&iLoop); pLoopCity != NULL; pLoopCity = m_pPlayer->nextCity(&iLoop))
		{
			CvString str;
			str += "// ";
			CvString strCityName;
			strCityName = pLoopCity->getName();
			str += strCityName;
			str += " \\\\";

			LogInfo(str, m_pPlayer, bShowOutput);

			for(uint ui = 0; ui < NUM_YIELD_TYPES; ui++)
			{
				//double fYield = pLoopCity->GetCityStrategyAI()->GetYieldAverage((YieldTypes)ui);
				//double fYieldDeficient = pLoopCity->GetCityStrategyAI()->GetDeficientYieldValue((YieldTypes)ui);
				CvString strYield;
				switch(ui)
				{
				case YIELD_FOOD:
					strYield = "food       ";
					break;
				case YIELD_PRODUCTION:
					strYield = "production ";
					break;
				case YIELD_SCIENCE:
					strYield = "science    ";
					break;
				case YIELD_GOLD:
					strYield = "gold       ";
					break;
				case YIELD_CULTURE:
					strYield = "culture    ";
					break;
				case YIELD_FAITH:
					strYield = "faith      ";
					break;
				case YIELD_TOURISM:
					strYield = "tourism    ";
					break;
				case YIELD_GOLDEN_AGE_POINTS:
					strYield = "goldenage  ";
					break;
				}

				CvString strNumbers;
				strNumbers.Format("%d, %d", pLoopCity->GetCityStrategyAI()->GetBestYieldAverageTimes100((YieldTypes)ui), pLoopCity->GetCityStrategyAI()->GetYieldDeltaTimes100((YieldTypes)ui));

				//int iYieldAdjusted = (int)workerround(fYield * 100);
				//int iYieldDeficientAdjacent = (int)workerround(fYieldDeficient * 100);

				//strNumbers.Format("%d / %d", iYieldAdjusted, iYieldDeficientAdjacent);
				strYield += strNumbers;

				if(ui == pLoopCity->GetCityStrategyAI()->GetFocusYield())
				{
					strYield += " *";
				}

				//if (iYieldAdjusted < iYieldDeficientAdjacent)
				//{
				//if (GetDeficientYield(pLoopCity, false) != GetDeficientYield(pLoopCity, true))
				//{
				//	strYield += "  Problem, but happiness over is overriding it";
				//}
				//else
				//{
				//	strYield += "  PROBLEM!!";
				//}
				//}
				LogInfo(strYield, m_pPlayer, bShowOutput);
			}

			str = "\\\\ end ";
			str += strCityName;
			str += " //";
			LogInfo(str, m_pPlayer, bShowOutput);
		}
	}
}

int GetPlotYield(CvPlot* pPlot, YieldTypes eYield)
{
	if(pPlot->getTerrainType() == NO_TERRAIN)
	{
		return 0;
	}

	return pPlot->calculateNatureYield(eYield, NO_TEAM);;
}

void CvBuilderTaskingAI::ConnectCitiesToCapital(CvCity* pPlayerCapital, CvCity* pTargetCity, RouteTypes eRoute)
{
	bool bMajorMinorConnection = false;
	if(pTargetCity->getOwner() != pPlayerCapital->getOwner())
	{
		bMajorMinorConnection = true;
	}

	bool bIndustrialRoute = false;
	if(GC.getGame().GetIndustrialRoute() == eRoute)
	{
		bIndustrialRoute = true;
	}

	// if we already have a connection, bail out
	if(bIndustrialRoute && pTargetCity->IsIndustrialRouteToCapital())
	{
		return;
	}
	else if(m_pPlayer->IsCapitalConnectedToCity(pTargetCity, eRoute))
	{
		return;
	}

	int iGoldForRoute = 0;
	if(!bMajorMinorConnection)
	{
		iGoldForRoute = m_pPlayer->GetTreasury()->GetCityConnectionRouteGoldTimes100(pTargetCity) / 100;
	}

	CvRouteInfo* pRouteInfo = GC.getRouteInfo(eRoute);
	if(!pRouteInfo)
	{
		return;
	}
	int iMaintenancePerTile = pRouteInfo->GetGoldMaintenance();
	if(iMaintenancePerTile < 0)  // div by zero check
	{
		return;
	}

	// build a path between the two cities
	int iPathfinderFlags = m_pPlayer->GetID();
	int iRouteValue = eRoute + 1;
	// assuming that there are fewer than 256 players
	iPathfinderFlags |= (iRouteValue << 8);
	bool bFoundPath = GC.GetBuildRouteFinder().GeneratePath(pPlayerCapital->plot()->getX(), pPlayerCapital->plot()->getY(), pTargetCity->plot()->getX(), pTargetCity->plot()->getY(), iPathfinderFlags);

	//  if no path, then bail!
	if(!bFoundPath)
	{
		return;
	}

	// walk the path
	CvPlot* pPlot = NULL;

	// go through the route to see how long it is and how many plots already have roads
	int iRoadLength = 0;
	int iPlotsNeeded = 0;
	CvAStarNode* pNode = GC.GetBuildRouteFinder().GetLastNode();
	while(pNode)
	{
		pPlot = GC.getMap().plotCheckInvalid(pNode->m_iX, pNode->m_iY);
		pNode = pNode->m_pParent;
		if(!pPlot)
		{
			break;
		}

		CvCity* pCity = pPlot->getPlotCity();
		if(NULL != pCity && pCity->getTeam() == m_pPlayer->getTeam())
		{
			continue;
		}

		if(pPlot->networkRoute(m_pPlayer->getTeam()) == eRoute)
		{
			// if this is already a trade route or someone else built it, we can count is as free
			if(pPlot->IsTradeRoute(m_pPlayer->GetID()) || pPlot->GetPlayerResponsibleForRoute() != m_pPlayer->GetID())
			{
				continue;
			}
			iRoadLength++;
		}
		else
		{
			iRoadLength++;
			iPlotsNeeded++;
		}
	}

	// This is very odd
	if(iRoadLength <= 0 || iPlotsNeeded <= 0)
	{
		return;
	}


	short sValue = -1;
	int iProfit = iGoldForRoute - (iRoadLength * iMaintenancePerTile);
	if(bIndustrialRoute)
	{
		if(iProfit >= 0)
		{
			sValue = MAX_SHORT;
		}
		else if(m_pPlayer->calculateGoldRate() + iProfit >= 0)
		{
			sValue = pTargetCity->getYieldRate(YIELD_PRODUCTION, false) * GC.getINDUSTRIAL_ROUTE_PRODUCTION_MOD();
		}
		else
		{
			return;
		}
	}
	else if(bMajorMinorConnection)
	{
		sValue = min(GC.getMINOR_CIV_ROUTE_QUEST_WEIGHT() / iPlotsNeeded, MAX_SHORT);
	}
	else // normal route
	{
		// is this route worth building?
		if(iProfit < 0)
		{
			return;
		}

		int iValue = (iGoldForRoute * 100) / (iRoadLength * (iMaintenancePerTile + 1));
		iValue = (iValue * iRoadLength) / iPlotsNeeded;
		sValue = min(iValue, MAX_SHORT);
	}

	pPlot = NULL;
	pNode = GC.GetBuildRouteFinder().GetLastNode();

	int iGameTurn = GC.getGame().getGameTurn();

	while(pNode)
	{
		pPlot = GC.getMap().plotCheckInvalid(pNode->m_iX, pNode->m_iY);
		pNode = pNode->m_pParent;

		if(!pPlot)
		{
			break;
		}

		if(pPlot->networkRoute(m_pPlayer->getTeam()) == eRoute)
		{
			continue;
		}

		// if we already know about this plot, continue on
		if(pPlot->GetBuilderAIScratchPadTurn() == iGameTurn && pPlot->GetBuilderAIScratchPadPlayer() == m_pPlayer->GetID())
		{
			if(sValue > pPlot->GetBuilderAIScratchPadValue())
			{
				pPlot->SetBuilderAIScratchPadValue(sValue);
				pPlot->SetBuilderAIScratchPadRoute(eRoute);
			}
			continue;
		}

		// mark nodes and reset values
		pPlot->SetBuilderAIScratchPadTurn(iGameTurn);
		pPlot->SetBuilderAIScratchPadPlayer(m_pPlayer->GetID());
		pPlot->SetBuilderAIScratchPadValue(sValue);
		pPlot->SetBuilderAIScratchPadRoute(eRoute);

		// add nodes that are not in territory to extra list
		// minors should not build out of their borders when they are doing a major/minor connection, only when connecting their two cities
		if(!(m_pPlayer->isMinorCiv() && bMajorMinorConnection))
		{
			if(pPlot->getOwner() != m_pPlayer->GetID())
			{
				m_aiNonTerritoryPlots.push_back(GC.getMap().plotNum(pPlot->getX(), pPlot->getY()));
			}
		}
	}
}

void CvBuilderTaskingAI::ConnectCitiesForScenario(CvCity* pCity1, CvCity* pCity2, RouteTypes eRoute)
{
	// don't connect cities from different owners
	if(pCity1->getOwner() != pCity2->getOwner())
	{
		return;
	}

	// if we already have a connection, bail out
	if (m_pPlayer->IsCityConnectedToCity(pCity1, pCity2, eRoute, true))
	{
		return;
	}

	// build a path between the two cities
	int iPathfinderFlags = m_pPlayer->GetID();
	int iRouteValue = eRoute + 1;
	// assuming that there are fewer than 256 players
	iPathfinderFlags |= (iRouteValue << 8);
	bool bFoundPath = GC.GetBuildRouteFinder().GeneratePath(pCity1->plot()->getX(), pCity1->plot()->getY(), pCity2->plot()->getX(), pCity2->plot()->getY(), iPathfinderFlags);

	//  if no path, then bail!
	if(!bFoundPath)
	{
		return;
	}

	CvPlot* pPlot = NULL;
	CvAStarNode* pNode = GC.GetBuildRouteFinder().GetLastNode();
	int iGameTurn = GC.getGame().getGameTurn();

	while(pNode)
	{
		pPlot = GC.getMap().plotCheckInvalid(pNode->m_iX, pNode->m_iY);
		pNode = pNode->m_pParent;

		if(!pPlot)
		{
			break;
		}

		if(pPlot->networkRoute(m_pPlayer->getTeam()) == eRoute)
		{
			continue;
		}

		// if we already know about this plot, continue on
		if(pPlot->GetBuilderAIScratchPadTurn() == iGameTurn && pPlot->GetBuilderAIScratchPadPlayer() == m_pPlayer->GetID())
		{
			continue;
		}

		// mark nodes and reset values
		pPlot->SetBuilderAIScratchPadTurn(iGameTurn);
		pPlot->SetBuilderAIScratchPadPlayer(m_pPlayer->GetID());
		pPlot->SetBuilderAIScratchPadValue(1000);
		pPlot->SetBuilderAIScratchPadRoute(eRoute);

		// add nodes that are not in territory to extra list
		if(pPlot->getOwner() != m_pPlayer->GetID())
		{
			m_aiNonTerritoryPlots.push_back(GC.getMap().plotNum(pPlot->getX(), pPlot->getY()));
		}
	}
}

/// Looks at city connections and marks plots that can be added as routes by EvaluateBuilder
void CvBuilderTaskingAI::UpdateRoutePlots(void)
{
	m_aiNonTerritoryPlots.clear();

	// if there are fewer than 2 cities, we don't need to run this function
	if(m_pPlayer->GetCityConnections()->GetNumConnectableCities() < 2)
	{
		return;
	}

	RouteTypes eBestRoute = m_pPlayer->getBestRoute();
	if(eBestRoute == NO_ROUTE)
	{
		return;
	}

	// find a builder, if I don't have a builder, bail!
	CvUnit* pBuilder = NULL;
	CvUnit* pLoopUnit;
	int iLoopUnit;
	for(pLoopUnit = m_pPlayer->firstUnit(&iLoopUnit); pLoopUnit != NULL; pLoopUnit = m_pPlayer->nextUnit(&iLoopUnit))
	{
		if(pLoopUnit->AI_getUnitAIType() == UNITAI_WORKER)
		{
			pBuilder = pLoopUnit;
			break;
		}
	}

	// If there's no builder, bail!
	if(!pBuilder)
	{
		return;
	}

	// updating plots that are part of the road network
	CvCityConnections* pCityConnections = m_pPlayer->GetCityConnections();

	for(int i = 0; i < GC.getNumBuildInfos(); i++)
	{
		BuildTypes eBuild = (BuildTypes)i;
		CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
		if(!pkBuild)
		{
			continue;
		}

		RouteTypes eRoute = (RouteTypes)pkBuild->getRoute();
		if(eRoute == NO_ROUTE)
		{
			continue;
		}

		if(GC.getBuildInfo(eBuild)->getTechPrereq() != NO_TECH)
		{
			bool bHasTech = GET_TEAM(m_pPlayer->getTeam()).GetTeamTechs()->HasTech((TechTypes)GC.getBuildInfo(eBuild)->getTechPrereq());
			if(!bHasTech)
			{
				continue;
			}
		}

		for(uint uiFirstCityIndex = 0; uiFirstCityIndex < pCityConnections->m_aiCityPlotIDs.size(); uiFirstCityIndex++)
		{
			for(uint uiSecondCityIndex = uiFirstCityIndex + 1; uiSecondCityIndex < pCityConnections->m_aiCityPlotIDs.size(); uiSecondCityIndex++)
			{
				// get the two cities
				CvCity* pFirstCity  = pCityConnections->GetCityFromIndex(uiFirstCityIndex);
				CvCity* pSecondCity = pCityConnections->GetCityFromIndex(uiSecondCityIndex);
				CvCity* pPlayerCapitalCity = NULL;
				CvCity* pTargetCity = NULL;

				if(!pFirstCity || !pSecondCity)
				{
					continue;
				}

				bool bConnectOnlyCapitals = (bool)GC.getCITY_CONNECTIONS_CONNECT_TO_CAPITAL();
				if (bConnectOnlyCapitals)
				{
					// only need to build roads to the capital
					if(!pFirstCity->isCapital() && !pSecondCity->isCapital())
					{
						continue;
					}

					if(pFirstCity->isCapital() && pFirstCity->getOwner() == m_pPlayer->GetID())
					{
						pPlayerCapitalCity = pFirstCity;
						pTargetCity = pSecondCity;
					}
					else
					{
						pPlayerCapitalCity = pSecondCity;
						pTargetCity = pFirstCity;
					}
					ConnectCitiesToCapital(pPlayerCapitalCity, pTargetCity, eRoute);
				}
				else
				{
					ConnectCitiesForScenario(pFirstCity, pSecondCity, eBestRoute);
				}
			}
		}
	}
}

void CvBuilderTaskingAI::UpdateKeepFeatures(CvPlayer* pPlayer)
{
	for(uint ui = 0; ui < NUM_YIELD_TYPES; ui++)
	{
		YieldTypes eYield = (YieldTypes)ui;
		for(int iJ = 0; iJ < GC.getNumFeatureInfos(); iJ++)
		{
			FeatureTypes eFeature = (FeatureTypes)iJ;
			if(pPlayer->GetPlayerTraits()->GetCityYieldModifierFromAdjacentFeature(eFeature, eYield) > 0) m_vKeepAdjacentFeatures[eFeature] = true;
			else if(pPlayer->GetPlayerTraits()->GetCityYieldPerAdjacentFeature(eFeature, eYield) > 0) m_vKeepAdjacentFeatures[eFeature] = true;
		}
	}
}

namespace {
using namespace RiverAI;

CvPlot* riverAdjacent(CvPlot* p,int d)
{
	return plotDirection(p->getX(),p->getY(),(DirectionTypes)((d+1)%6));
}

// Label the navigable approaches to our ports and fleets. Unexplored water
// never supplies a destination or a shortcut. Bound searches per player-turn.
struct ShippingDemand
{
	struct Reach { int target, distance; };
	TeamTypes team;
	std::map<int,Reach> reach;
	std::set<int> trapped;
	std::vector<CvPlot*> frontier;
	std::map<std::pair<int,int>,int> distances;
	int remaining;
	explicit ShippingDemand(TeamTypes t):team(t),remaining(16000) {}
	bool navigable(CvPlot* p) const
	{
		return p && p->isRevealed(team) && !p->isImpassable() &&
			(p->getTeam()==NO_TEAM || p->getTeam()==team || GET_TEAM(p->getTeam()).IsAllowsOpenBordersToTeam(team)) &&
			(p->isNavalWater() || (p->isVisible(team) && p->canalOpen()));
	}
	void seed(CvPlot* p,int target,int steps)
	{
		if(!navigable(p) || reach.count(p->GetPlotIndex())) return;
		Reach value={target,steps};
		reach[p->GetPlotIndex()]=value;
		frontier.push_back(p);
	}
	void expand()
	{
		for(size_t i=0;i<frontier.size() && i<8000;++i)
		{
			CvPlot* p=frontier[i];
			Reach from=reach[p->GetPlotIndex()];
			if(from.distance>=8) continue;
			for(int d=0;d<6;++d)
			{
				CvPlot* q=riverAdjacent(p,d);
				if(navigable(q) && p->canalEdge(*q)) seed(q,from.target,from.distance+1);
			}
		}
	}
	int distance(int a,int b)
	{
		if(a>b) std::swap(a,b);
		const auto key=std::make_pair(a,b);
		if(distances.count(key)) return distances[key];
		std::vector<std::pair<CvPlot*,int> > queue;
		queue.push_back(std::make_pair(GC.getMap().plotByIndex(a),0));
		std::set<int> visited;
		visited.insert(a);
		for(size_t j=0;j<queue.size();++j)
		{
			if(--remaining<0) return 0; // Unknown, not proof of disconnection.
			CvPlot* p=queue[j].first;
			int steps=queue[j].second+1;
			// All qualifying proposals save at least 30% beyond this horizon.
			if(steps>48) return distances[key]=48;
			for(int d=0;d<6;++d)
			{
				CvPlot* q=riverAdjacent(p,d);
				if(!navigable(q) || !p->canalEdge(*q)) continue;
				if(q->GetPlotIndex()==b) return distances[key]=steps;
				if(visited.insert(q->GetPlotIndex()).second) queue.push_back(std::make_pair(q,steps));
			}
		}
		return distances[key]=-1;
	}
	int operator()(int a,int b,int via)
	{
		if(a==b) return 0;
		// A fleet cut off in a lake or inland river needs a way out even
		// without an owned port on the open sea. Confirm disconnection.
		if(trapped.size() && (!reach.count(a) || !reach.count(b) || reach[a].target==reach[b].target))
		{
			for(int side=0;side<2;++side)
			{
				int in=side?b:a, out=side?a:b;
				CvPlot* coast=GC.getMap().plotByIndex(out);
				if(!reach.count(in) || !trapped.count(reach[in].target) ||
					!coast->isWater() || coast->isLake() || !navigable(coast)) continue;
				if(distance(reach[in].target,out)<0) return 400-via-reach[in].distance;
			}
		}
		if(!reach.count(a) || !reach.count(b)) return 0;
		const Reach left=reach[a],right=reach[b];
		if(left.target==right.target) return 0;
		int old=distance(left.target,right.target);
		int proposed=left.distance+right.distance+via;
		if(old<0) return 450-proposed;
		if(!shortcut(old,proposed)) return 0;
		return 200+old-proposed;
	}
};

void priceIrrigation(Tile& t,CvPlot* p,PlayerTypes owner)
{
	if((!p->isBeingWorked() && !p->isCity()) || p->isWater() || p->isGreatRiverWater()) return;
	const ImprovementTypes imp=p->getImprovementType();
	if(p->IsImprovementPillaged()) return;
	CvTeam& team=GET_TEAM(p->getTeam());
	const bool fresh=p->isFreshWater();
	for(int i=0;i<3;++i)
	{
		const YieldTypes y=i==0?YIELD_FOOD:i==1?YIELD_PRODUCTION:YIELD_GOLD;
		const int weight=i==2?1:2;
		int base=p->waterworksBonus(imp,y,owner,p->isCity());
		t.wheelGain+=weight*(p->waterworksBonus(imp,y,owner,p->isCity(),Wheel)-base);
		t.channelGain+=weight*(p->waterworksBonus(imp,y,owner,p->isCity(),Channel)-base);
		t.bothGain+=weight*(p->waterworksBonus(imp,y,owner,p->isCity(),Wheel|Channel)-base);
		if(!fresh && imp!=NO_IMPROVEMENT)
		{
			const CvImprovementEntry* info=GC.getImprovementInfo(imp);
			t.freshGain+=weight*(info->GetFreshWaterYieldChange(y)
				+team.getImprovementFreshWaterYieldChange(imp,y)-team.getImprovementNoFreshWaterYieldChange(imp,y));
		}
	}
}
}

void CvBuilderTaskingAI::PlanRiverProjects(const std::list<CvPlot*>& plots)
{
	using namespace RiverAI;
	m_riverPlanTurn=GC.getGame().getGameTurn();
	m_riverProjects.clear();
	BuildTypes action[5]={NO_BUILD,NO_BUILD,NO_BUILD,NO_BUILD,NO_BUILD};
	ImprovementTypes improvement[5]={NO_IMPROVEMENT,NO_IMPROVEMENT,NO_IMPROVEMENT,NO_IMPROVEMENT,NO_IMPROVEMENT};
	for(BuildTypes build:m_aePlayerBuilds)
	{
		const ImprovementTypes imp=(ImprovementTypes)GC.getBuildInfo(build)->getImprovement();
		if(imp==NO_IMPROVEMENT) continue;
		int roleId=GC.getImprovementInfo(imp)->GetRiverWaterwork();
		if(roleId==Wheel || roleId==Channel || roleId==Canal)
		{
			action[roleId]=build;
			improvement[roleId]=imp;
		}
	}
	if(action[Wheel]==NO_BUILD && action[Canal]==NO_BUILD) return;
	const PlayerTypes owner=m_pPlayer->GetID();
	const TeamTypes team=m_pPlayer->getTeam();
	const auto tech=[team](const char* name) {
		TechTypes type=(TechTypes)GC.getInfoTypeForString(name,true);
		return type!=NO_TECH && GET_TEAM(team).GetTeamTechs()->HasTech(type);
	};
	const int stage=tech("TECH_COMBUSTION")?3:tech("TECH_STEAM_POWER")?2:action[Canal]!=NO_BUILD?1:0;
	int budget=m_pPlayer->calculateGoldRate();
	Board board;
	std::set<int> safe,blockedCities;
	for(CvPlot* p:plots)
	{
		if(!p || p->getOwner()!=owner || !p->isRevealed(team)) continue;
		int id=p->GetPlotIndex();
		safe.insert(id);
		Tile& t=board[id];
		for(int d=0;d<6;++d)
		{
			CvPlot* q=riverAdjacent(p,d);
			if(!q || !q->isRevealed(team)) continue;
			t.adj[d]=q->GetPlotIndex();
			board[t.adj[d]];
		}
	}
	bool shore=false;
	for(auto& entry:board)
	{
		const int id=entry.first;
		Tile& t=entry.second;
		CvPlot* p=GC.getMap().plotByIndex(id);
		t.river=p->isGreatRiverWater();
		t.sea=p->isWater();
		if(p->getOwner()!=owner && !p->isVisible(team)) continue;
		const ImprovementTypes imp=p->getImprovementType();
		if(imp!=NO_IMPROVEMENT) t.existing=GC.getImprovementInfo(imp)->GetRiverWaterwork();
		if(p->getAnyBuildProgress())
			for(int k=1;k<=Canal;k*=2) if(action[k]!=NO_BUILD && p->getBuildProgress(action[k])>0) t.pending=k;
		if(p->getOwner()!=owner) continue;
		CvCity* city=p->getWorkingCity();
		if(city && city->getOwner()==owner) t.city=city->GetID();
		t.damaged=p->IsImprovementPillaged();
		t.source=t.existing==Wheel && p->waterworkSupplied();
		t.live=t.existing==Channel && p->waterworkSupplied();
		priceIrrigation(t,p,owner);
		if(!safe.count(id) || m_pPlayer->IsPlotUnderImmediateThreat(*p)) continue;
		if(t.existing && t.damaged && m_eRepairBuild!=NO_BUILD && m_pPlayer->canBuild(p,m_eRepairBuild))
		{
			int priority=800000;
			if(t.existing==Wheel || t.existing==Channel)
			{
				// Prioritize cuts that left adjacent intact branches dry.
				for(int n:t.adj) if(n>=0 && safe.count(n))
				{
					CvPlot* q=GC.getMap().plotByIndex(n);
					if(q->getImprovementType()==improvement[Channel] && improvement[Channel]!=NO_IMPROVEMENT &&
						!q->IsImprovementPillaged() && !q->waterworkSupplied()) priority+=150000;
				}
			}
			m_riverProjects[id]=std::make_pair(m_eRepairBuild,priority);
			blockedCities.insert(t.city);
			continue;
		}
		if(budget<=0 || t.sea || p->isCity() || p->IsNaturalWonder(true) || p->isMountain() ||
			p->isImpassable() || p->getResourceType(team)!=NO_RESOURCE) continue;
		if(t.existing==Canal && !t.damaged && !p->canalOpen()) { t.allowed=Canal; shore=true; continue; }
		if(imp!=NO_IMPROVEMENT || (p->getAnyBuildProgress() && !t.pending)) continue;
		if(t.river)
		{
			if(action[Wheel]==NO_BUILD || (t.pending && t.pending!=Wheel) ||
				(p->GetBuilderAIScratchPadTurn()==m_riverPlanTurn && p->GetBuilderAIScratchPadPlayer()==owner) ||
				p->hasRiverRoadAccess() || !m_pPlayer->canBuild(p,action[Wheel])) continue;
			bool bank=false;
			for(int n:t.adj) if(safe.count(n))
			{
				CvPlot* q=GC.getMap().plotByIndex(n);
				if(!q->isNavalWater() && !q->isMountain() && !m_pPlayer->IsPlotUnderImmediateThreat(*q)) bank=true;
			}
			if(!bank) continue;
			t.allowed=Wheel;
			if(p->isBeingWorked()) t.wheelValue=2*p->calculateImprovementYieldChange(improvement[Wheel],YIELD_PRODUCTION,owner);
		}
		else if(p->isFlatlands() && p->getFeatureType()==NO_FEATURE)
		{
			for(int k=Channel;k<=Canal;k*=2)
				if(action[k]!=NO_BUILD && (!t.pending || t.pending==k) &&
					GC.getImprovementInfo(improvement[k])->GetTerrainMakesValid(p->getTerrainType())) t.allowed|=k;
			if((t.allowed&Channel) && p->isBeingWorked())
				t.fieldValue=2*(p->calculateImprovementYieldChange(improvement[Channel],YIELD_PRODUCTION,owner)-1);
			if((t.allowed&Canal) && !shore)
				for(int n:t.adj) if(n>=0 && GC.getMap().plotByIndex(n)->isNavalWater()) {shore=true;break;}
		}
	}
	if(budget<=0) return;
	std::vector<Project> candidates;
	irrigation(board,limit(stage,false),budget,candidates);
	if(shore && action[Canal]!=NO_BUILD && budget>=2)
	{
		ShippingDemand demand(team);
		int loop;
		for(CvCity* city=m_pPlayer->firstCity(&loop);city;city=m_pPlayer->nextCity(&loop))
		{
			CvPlot* anchor=NULL;
			for(int d=0;d<6;++d)
			{
				CvPlot* q=riverAdjacent(city->plot(),d);
				if(!demand.navigable(q) || q->isCanal()) continue;
				if(!anchor) anchor=q;
				demand.seed(q,anchor->GetPlotIndex(),q==anchor?0:1);
			}
		}
		for(CvUnit* u=m_pPlayer->firstUnit(&loop);u;u=m_pPlayer->nextUnit(&loop))
			if(u->getDomainType()==DOMAIN_SEA && u->IsCombatUnit() && u->plot())
				{
				CvPlot* berth=u->plot();
				const int id=berth->GetPlotIndex();
				demand.seed(berth,id,0);
				if(demand.reach.count(id) && (berth->isLake() ||
					(berth->isGreatRiverWater() && !berth->isGreatRiverSeaway())))
					demand.trapped.insert(demand.reach[id].target);
			}
		demand.expand();
		shipping(board,limit(stage,true),budget,demand,candidates);
	}
	std::sort(candidates.begin(),candidates.end(),better);
	std::set<int> beneficiaries;
	for(const auto& plan:candidates)
	{
		if(plan.cost>budget || blockedCities.count(plan.city)) continue;
		bool conflict=false;
		for(int id:plan.served) if(beneficiaries.count(id)) conflict=true;
		for(int id:plan.path)
		{
			if(m_riverProjects.count(id) || blockedCities.count(board[id].city)) conflict=true;
			for(int n:board[id].adj) if(m_riverProjects.count(n)) conflict=true;
		}
		CvPlot* target=GC.getMap().plotByIndex(plan.next);
		if(conflict || !m_pPlayer->canBuild(target,action[plan.role])) continue;
		for(int id:plan.path)
		{
			m_riverProjects[id]=std::make_pair(NO_BUILD,0);
			if(board[id].city>=0) blockedCities.insert(board[id].city);
		}
		beneficiaries.insert(plan.served.begin(),plan.served.end());
		budget-=plan.cost;
		const int weight=(plan.ongoing?350000:80000)+plan.score*300;
		m_riverProjects[plan.next]=std::make_pair(action[plan.role],weight);
		if(m_bLogging)
		{
			CvString text;
			text.Format("River project,%s,%d,%d,score,%d,maintenance,%d",GC.getBuildInfo(action[plan.role])->GetType(),
				target->getX(),target->getY(),plan.score,plan.cost);
			LogInfo(text,m_pPlayer);
		}
	}
}

int CorrectWeight(int iWeight)
{
	return min(iWeight,0x7FFFFF);
}

/// Use the flavor settings to determine what the worker should do
CvPlot* CvBuilderTaskingAI::RiverWorkPosition(CvUnit* worker, CvPlot* site, BuildTypes build)
{
	if(!site || !site->isGreatRiverWater() || worker->getDomainType() != DOMAIN_LAND || m_pPlayer->isHuman() ||
		worker->atPlot(*site)) return site;
	// Only use a bank for jobs whose target improvement opts into it.
	CvBuildInfo* action = build == NO_BUILD ? NULL : GC.getBuildInfo(build);
	if(!action) return site;
	const ImprovementTypes target = action->isRepair() ? site->getImprovementType() : (ImprovementTypes)action->getImprovement();
	const CvImprovementEntry* info = target == NO_IMPROVEMENT ? NULL : GC.getImprovementInfo(target);
	if(!info || !info->IsRiverBankBuild()) return site;
	CvPlot* best = NULL;
	int turns = MAX_INT;
	for(int d = 0; d < NUM_DIRECTION_TYPES; ++d)
	{
		CvPlot* bank = plotDirection(site->getX(), site->getY(), (DirectionTypes)d);
		if(!bank || bank->isNavalWater() || bank->isMountain() || bank->getOwner() != worker->getOwner() ||
			m_pPlayer->IsPlotUnderImmediateThreat(*bank)) continue;
		if(worker->atPlot(*bank)) return bank;
		if(bank->getNumFriendlyUnitsOfType(worker) >= bank->getUnitLimit()) continue;
		const int distance = TurnsToReachTarget(worker, bank);
		if(distance < turns) { best = bank; turns = distance; }
	}
	return best;
}

bool CvBuilderTaskingAI::EvaluateBuilder(CvUnit* pUnit, BuilderDirective* paDirectives, UINT uaDirectives, std::list<CvPlot*>& lPlayerPlots, bool bOnlyKeepBest, bool bOnlyEvaluateWorkersPlot, bool bLimit)
{
	// number of cities has changed mid-turn, so we need to re-evaluate what workers should do
	if(m_pPlayer->getNumCities() != m_iNumCities)
	{
		Update();
	}

	CvAssertMsg(uaDirectives > 0, "Need more than one directive");

	for(uint ui = 0; ui < uaDirectives; ui++)
	{
		paDirectives[ui].m_eDirective = BuilderDirective::NUM_DIRECTIVES;
	}

	m_aDirectives.clear();

	// check for no brainer bail-outs
	// if the builder is already building something
	if(pUnit->getBuildType() != NO_BUILD)
	{
		paDirectives[0].m_eDirective = BuilderDirective::BUILD_IMPROVEMENT;
		paDirectives[0].m_eBuild = pUnit->getBuildType();
		CvPlot* target = pUnit->currentBuildTarget();
		if(!target) return false;
		paDirectives[0].m_sX = target->getX();
		paDirectives[0].m_sY = target->getY();
		//inDirective.m_sGoldCost = 0;
		paDirectives[0].m_sMoveTurnsAway = 0;
		return true;
	}

	// Collect the plots that already hold a MISSIONAI_BUILD mission once per
	// evaluation. ShouldBuilderConsiderPlot() used to call AI_plotTargetMissionAIs()
	// for every plot, which walks all of the player's units. The set has to be
	// rebuilt on every call because ExecuteWorkerMove() pushes missions between
	// evaluations.
	std::tr1::unordered_set<int> missionPlots;
	int iUnitLoop;
	for(CvUnit* pLoopUnit = m_pPlayer->firstUnit(&iUnitLoop); pLoopUnit != NULL; pLoopUnit = m_pPlayer->nextUnit(&iUnitLoop))
	{
		if(pLoopUnit->GetMissionAIType() != MISSIONAI_BUILD)
		{
			continue;
		}

		CvPlot* pMissionPlot = pLoopUnit->GetMissionAIPlot();
		if(pMissionPlot != NULL)
		{
			missionPlots.insert(pMissionPlot->GetPlotIndex());
		}
	}

	// Filter the player wide build list down to the builds this unit can do at all.
	// Every plot below would otherwise walk the whole build table.
	std::vector<BuildTypes> aUnitBuilds;
	aUnitBuilds.reserve(m_aePlayerBuilds.size());
	CvUnitEntry& kUnitInfo = pUnit->getUnitInfo();
	for(BuildTypes eBuild : m_aePlayerBuilds)
	{
		if(kUnitInfo.GetBuilds(eBuild) || pUnit->IsPromotionBuilds(eBuild))
		{
			aUnitBuilds.push_back(eBuild);
		}
	}

	const bool useRiverPlans = !m_pPlayer->isHuman() && pUnit->getDomainType()==DOMAIN_LAND;
	if(useRiverPlans && !bOnlyEvaluateWorkersPlot && m_riverPlanTurn!=GC.getGame().getGameTurn())
		PlanRiverProjects(lPlayerPlots);

	// go through all the plots the player has under their control
	for(auto *pPlot : lPlayerPlots)
	{
		// distance weight
		// find how many turns the plot is away
		int iMoveTurnsAway = FindTurnsAway(pUnit, pPlot, bLimit);
		if(iMoveTurnsAway < 0)
		{
			if(m_bLogging)
			{
				CvString strLog;
				strLog.Format("unitx: %d unity: %d, plotx: %d ploty: %d, can't find path", pUnit->getX(), pUnit->getY(), pPlot->getX(), pPlot->getY());
				LogInfo(strLog, m_pPlayer);
			}

			continue;
		}

		if(!ShouldBuilderConsiderPlot(pUnit, pPlot, missionPlots))
		{
			continue;
		}

		if(useRiverPlans)
		{
			const auto job=m_riverProjects.find(pPlot->GetPlotIndex());
			if(job!=m_riverProjects.end())
			{
				const BuildTypes build=job->second.first;
				if(build!=NO_BUILD && (kUnitInfo.GetBuilds(build) || pUnit->IsPromotionBuilds(build)) &&
					!m_pPlayer->IsPlotUnderImmediateThreat(*pPlot) && m_pPlayer->canBuild(pPlot,build))
				{
					BuilderDirective order;
					order.m_eDirective=build==m_eRepairBuild?BuilderDirective::REPAIR:BuilderDirective::BUILD_IMPROVEMENT;
					order.m_eBuild=build;
					order.m_eResource=NO_RESOURCE;
					order.m_sX=pPlot->getX();
					order.m_sY=pPlot->getY();
					order.m_sMoveTurnsAway=iMoveTurnsAway;
					m_aDirectives.push_back(order,CorrectWeight(job->second.second/(1+iMoveTurnsAway)));
				}
				continue;
			}
			// Never replace a live, dry or damaged utility with a local yield upgrade.
			ImprovementTypes existing=pPlot->getImprovementType();
			if(existing!=NO_IMPROVEMENT && GC.getImprovementInfo(existing)->GetRiverWaterwork())
			{
				if(!pPlot->isGreatRiverWater()) AddRouteDirectives(pUnit,pPlot,iMoveTurnsAway);
				continue;
			}
		}

		if(pPlot->isGreatRiverWater() && pUnit->getDomainType() == DOMAIN_LAND && !m_pPlayer->isHuman())
		{
			const bool planned = pPlot->GetBuilderAIScratchPadTurn() == GC.getGame().getGameTurn() &&
				pPlot->GetBuilderAIScratchPadPlayer() == pUnit->getOwner();
			const bool repair = pPlot->IsImprovementPillaged();
			// Complete a gap between existing roads even if the connection planner
			// did not select this tile this turn. This includes replacing a ferry.
			const bool gap = !planned && !repair && !pPlot->hasGreatRiverBridge() &&
				pPlot->getOwner() == pUnit->getOwner() && pPlot->hasRiverRoadAccess();
			BuildTypes build = (planned || repair || gap || pPlot->hasGreatRiverBridge()) ? pPlot->plannedRiverCrossing(pUnit->getOwner(), true, pUnit) : NO_BUILD;
			const bool buildingBridge = !repair && build != NO_BUILD;
			if(build == NO_BUILD)
				build = pPlot->plannedRiverCrossing(pUnit->getOwner(), false, pUnit);
			if(build != NO_BUILD)
			{
				BuilderDirective order;
				order.m_eDirective = repair ? BuilderDirective::REPAIR : BuilderDirective::BUILD_IMPROVEMENT;
				order.m_eBuild = build;
				order.m_eResource = NO_RESOURCE;
				order.m_sX = pPlot->getX();
				order.m_sY = pPlot->getY();
				order.m_sMoveTurnsAway = iMoveTurnsAway;
				int weight = repair ? GC.getBUILDER_TASKING_BASELINE_REPAIR() : GC.getBUILDER_TASKING_BASELINE_BUILD_ROUTES();
				if(!planned && !repair && !gap)
				{
					const int percent = GC.getDefineINT("SPGR_AI_UPGRADE_PERCENT", false);
					weight = (int)((long long)weight * (percent > 0 ? min(percent, 100) : 50) / 100);
				}
				weight = GetBuildCostWeight(weight / (iMoveTurnsAway + 1), pPlot, build);
				weight += GetBuildTimeWeight(pUnit, pPlot, build, false, iMoveTurnsAway);
				// Value a planned span like the roads leading to it. A working ferry
				// between finished roads is also a proven gap after the plan expires.
				if(buildingBridge)
				{
					int benefit = planned ? pPlot->GetBuilderAIScratchPadValue() : 1;
					if(pPlot->hasGreatRiverFerry() && (gap || pPlot->hasRiverRoadAccess()))
					{
						const int floorValue = GC.getDefineINT("SPGR_AI_FERRY_BENEFIT", false);
						benefit = max(benefit, (floorValue > 0 ? floorValue : 10));
					}
					if(benefit > 1 && weight > 0)
						weight = weight > 0x7FFFFF / benefit ? 0x7FFFFF : weight * benefit;
				}
				m_aDirectives.push_back(order, CorrectWeight(weight));
			}
			continue;
		}

		UpdateCurrentPlotYields(pPlot);

		//AddRepairDirectives(pUnit, pPlot, iMoveTurnsAway);
		AddRouteDirectives(pUnit, pPlot, iMoveTurnsAway);
		AddImprovingResourcesDirectives(pUnit, pPlot, iMoveTurnsAway, aUnitBuilds);
		AddImprovingPlotsDirectives(pUnit, pPlot, iMoveTurnsAway, aUnitBuilds);
		AddChopDirectives(pUnit, pPlot, iMoveTurnsAway, aUnitBuilds);
		AddScrubFalloutDirectives(pUnit, pPlot, iMoveTurnsAway);
		// only AIs have permission to remove roads
		/*if(!m_pPlayer->isHuman())
		{
			//AddRemoveUselessRoadDirectives(pUnit, pPlot, iMoveTurnsAway);
		}*/
	}

	// we need to evaluate the tiles outside of our territory to build roads
	for(uint ui = 0; ui < m_aiNonTerritoryPlots.size(); ui++)
	{
		//FAssertMsg(!m_pPlayer->isMinorCiv(), "MinorCivs should have no nonterritory plots");
		CvPlot* pPlot = GC.getMap().plotByIndex(m_aiNonTerritoryPlots[ui]);
		CvAssertMsg(pPlot != NULL, "Plot should not be NULL");
		if(!pPlot)
			continue;

		if(bOnlyEvaluateWorkersPlot)
		{
			if(pPlot != pUnit->plot())
			{
				continue;
			}
		}

		// distance weight
		// find how many turns the plot is away
		int iMoveTurnsAway = FindTurnsAway(pUnit, pPlot, bLimit);
		if(iMoveTurnsAway < 0)
		{
			if(m_bLogging)
			{
				CvString strLog;
				strLog.Format("unitx: %d unity: %d, plotx: %d ploty: %d, Evaluating out of territory plot, can't find path", pUnit->getX(), pUnit->getY(), pPlot->getX(), pPlot->getY());
				LogInfo(strLog, m_pPlayer);
			}

			continue;
		}

		if(!ShouldBuilderConsiderPlot(pUnit, pPlot, missionPlots))
		{
			continue;
		}

		if(m_bLogging)
		{
			CvString strLog;
			strLog.Format("x: %d y: %d, Evaluating out of territory plot", pPlot->getX(), pPlot->getY());
			LogInfo(strLog, m_pPlayer);
		}

		//AddRepairDirectives(pUnit, pPlot, iMoveTurnsAway);
		AddRouteDirectives(pUnit, pPlot, iMoveTurnsAway);
	}

	m_aDirectives.StableSortItems();

	int iBestWeight = 0;

	int iAssignIndex = 0;
	for(int i = 0; i < m_aDirectives.size(); i++)
	{
		// If this target was far away, we only estimated the time to get there.  We need to be sure we have a real path there
		CvPlot* pTarget = GC.getMap().plot(m_aDirectives.GetElement(i).m_sX, m_aDirectives.GetElement(i).m_sY);
		CvAssertMsg(pTarget != NULL, "Not expecting the target to be NULL");
		if(!pTarget)
			continue;

#if 0	// KWG: We are now always doing a raw estimate when gathering the directives
		int iPlotDistance = plotDistance(pUnit->getX(), pUnit->getY(), pTarget->getX(), pTarget->getY());
		if(iPlotDistance >= GC.getAI_HOMELAND_ESTIMATE_TURNS_DISTANCE())
#endif
		{
			CvPlot* position = RiverWorkPosition(pUnit, pTarget, m_aDirectives.GetElement(i).m_eBuild);
			if(!position || TurnsToReachTarget(pUnit, position) == MAX_INT)
			{
				// No path, need to pick a new directive
				continue;
			}
		}

		if(iBestWeight == 0)
		{
			iBestWeight = m_aDirectives.GetWeight(i);
		}

		if(bOnlyKeepBest)
		{
			int iWeight = m_aDirectives.GetWeight(i);
			if(iWeight < iBestWeight * 3 / 4)
			{
				break;
			}
		}

		BuilderDirective directive = m_aDirectives.GetElement(i);
		paDirectives[iAssignIndex] = directive;
		iAssignIndex++;

		// if we shouldn't copy over any more directives, then break
		if(iAssignIndex >= (int)uaDirectives)
		{
			break;
		}
	}

	if(m_bLogging)
	{
		if(m_aDirectives.size() > 0)
		{
			//LogFlavors(NO_FLAVOR);
		}

		LogDirectives(pUnit);
	}

	//if (m_aDirectives.size() > 0 && iAssignIndex > 0)
	if(iAssignIndex > 0)
	{
		if(m_bLogging)
		{
			LogDirective(paDirectives[0], pUnit, -1, true /*bChosen*/);
		}
		return true;
	}

	return false;
}


/// Evaluating a plot to see if we can build resources there
void CvBuilderTaskingAI::AddImprovingResourcesDirectives(CvUnit* pUnit, CvPlot* pPlot, int iMoveTurnsAway, const std::vector<BuildTypes>& aUnitBuilds)
{
	ImprovementTypes eExistingPlotImprovement = pPlot->getImprovementType();

	// Do we have a special improvement here? (great person improvement, gifted improvement from major civ)
	if(eExistingPlotImprovement != NO_IMPROVEMENT && pPlot->HasSpecialImprovement() && !pPlot->IsImprovementPillaged())
	{
		return;
	}

	// check to see if a resource is here. If not, bail out!
	ResourceTypes eResource = pPlot->getResourceType(m_pPlayer->getTeam());
	if(eResource == NO_RESOURCE)
	{
		return;
	}

	CvResourceInfo* pkResource = GC.getResourceInfo(eResource);
	if(pkResource->getResourceUsage() == RESOURCEUSAGE_BONUS)
	{
		// evaluate bonus resources as normal improvements
		return;
	}

	// A pillaged resource improvement can be repaired through any build that defines it, even
	// when this player could not build it from scratch; walk that build too.
	std::vector<BuildTypes> aPillagedSourceBuilds;
	const std::vector<BuildTypes>* pBuildsToWalk = &aUnitBuilds;
	if(pPlot->IsImprovementPillaged() && eExistingPlotImprovement != NO_IMPROVEMENT)
	{
		const BuildTypes eSourceBuild = GetBuildTypeFromImprovement(eExistingPlotImprovement);
		if(eSourceBuild != NO_BUILD && std::find(aUnitBuilds.begin(), aUnitBuilds.end(), eSourceBuild) == aUnitBuilds.end())
		{
			aPillagedSourceBuilds = aUnitBuilds;
			aPillagedSourceBuilds.push_back(eSourceBuild);
			pBuildsToWalk = &aPillagedSourceBuilds;
		}
	}

	// loop through the build types to find one that we can use
	BuildTypes eOriginalBuild;
	for(BuildTypes eBuild : *pBuildsToWalk)
	{
		CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
		if(pkBuild == NULL)
			continue;

		eOriginalBuild = eBuild;
		ImprovementTypes eImprovement = (ImprovementTypes)pkBuild->getImprovement();
		if(eImprovement == NO_IMPROVEMENT)
		{
			continue;
		}

		CvImprovementEntry* pkImprovementInfo = GC.getImprovementInfo(eImprovement);
		if(pkImprovementInfo == NULL || !pkImprovementInfo->IsImprovementResourceTrade(eResource))
		{
			continue;
		}

		if(eImprovement == eExistingPlotImprovement)
		{
			if(pPlot->IsImprovementPillaged())
			{
				eBuild = m_eRepairBuild;
			}
			else
			{
				// this plot already has the appropriate improvement to use the resource
				break;
			}
		}
		else
		{
			// Do we have a special improvement here? (great person improvement, gifted improvement from major civ)
			if (eExistingPlotImprovement != NO_IMPROVEMENT && pPlot->HasSpecialImprovement())
				continue;
		}

		if(!pUnit->canBuild(pPlot, eBuild))
		{
			break;
		}

		BuilderDirective::BuilderDirectiveType eDirectiveType = BuilderDirective::BUILD_IMPROVEMENT_ON_RESOURCE;
		int iWeight = GC.getBUILDER_TASKING_BASELINE_BUILD_RESOURCE_IMPROVEMENTS();
		if(eBuild == m_eRepairBuild)
		{
			eDirectiveType = BuilderDirective::REPAIR;
			iWeight = GC.getBUILDER_TASKING_BASELINE_REPAIR();
		}

		iWeight = GetBuildCostWeight(iWeight, pPlot, eBuild);

		// this is to deal with when the plot is already improved with another improvement that doesn't enable the resource
		int iInvestedImprovementTime = 0;
		if(eExistingPlotImprovement != NO_IMPROVEMENT)
		{
			BuildTypes eExistingBuild = GetBuildTypeFromImprovement(eExistingPlotImprovement);

			if(eExistingBuild != NO_BUILD)
			{
				iInvestedImprovementTime = pPlot->getBuildTime(eExistingBuild, m_pPlayer->GetID());
			}
		}

		int iBuildTimeWeight = GetBuildTimeWeight(pUnit, pPlot, eBuild, DoesBuildHelpRush(pUnit, pPlot, eBuild), iInvestedImprovementTime + iMoveTurnsAway);
		iWeight += iBuildTimeWeight;
		iWeight = CorrectWeight(iWeight);

		iWeight += GetResourceWeight(eResource, eImprovement, pPlot->getNumResource());
		iWeight = CorrectWeight(iWeight);

		int iScore = GetCachedPlotScore(pPlot, eBuild, eImprovement, eExistingPlotImprovement);
		if(iScore > 0)
		{
			long long i64Value = (long long)iWeight;
			i64Value *= iScore;
			iWeight = (int)std::min((long long)0x6FFFFFFF, i64Value);
		}

		{
			CvCity* pLogCity = NULL;
			int iProduction = pPlot->getFeatureProduction(eBuild, pUnit->getOwner(), &pLogCity);
			if(DoesBuildHelpRush(pUnit, pPlot, eBuild))
			{
				iWeight += iProduction; // a nominal benefit for choosing this production

				if(m_bLogging)
				{
					CvString strLog;
					strLog.Format("Helps rush, %d", iProduction);
					LogInfo(strLog, m_pPlayer);
				}
			}
		}

		// if we're going backward, bail out!
		if(iWeight <= 0)
		{
			continue;
		}

		BuilderDirective directive;
		directive.m_eDirective = eDirectiveType;
		directive.m_eBuild = eBuild;
		directive.m_eResource = eResource;
		directive.m_sX = pPlot->getX();
		directive.m_sY = pPlot->getY();
		//directive.m_iGoldCost = m_pPlayer->getBuildCost(pPlot, eBuild);
		directive.m_sMoveTurnsAway = iMoveTurnsAway;

		if(m_bLogging)
		{
			CvString strTemp;
			strTemp.Format("%d, Build Time Weight, %d, Weight, %d", pUnit->GetID(), iBuildTimeWeight, iWeight);
			LogInfo(strTemp, m_pPlayer);
		}

		m_aDirectives.push_back(directive, iWeight);
	}
}

/// Evaluating a plot to determine what improvement could be best there
void CvBuilderTaskingAI::AddImprovingPlotsDirectives(CvUnit* pUnit, CvPlot* pPlot, int iMoveTurnsAway, const std::vector<BuildTypes>& aUnitBuilds)
{
	ImprovementTypes eExistingImprovement = pPlot->getImprovementType();

	// Do we have a special improvement here? (great person improvement, gifted improvement from major civ)
	if(eExistingImprovement != NO_IMPROVEMENT && pPlot->HasSpecialImprovement() && !pPlot->IsImprovementPillaged())
	{
		return;
	}

	// if it's not within a city radius
	if(!pPlot->isWithinTeamCityRadius(pUnit->getTeam()))
	{
		return;
	}

	// check to see if a non-bonus resource is here. if so, bail out!
	ResourceTypes eResource = pPlot->getResourceType(m_pPlayer->getTeam());
	if(eResource != NO_RESOURCE)
	{
		if(GC.getResourceInfo(eResource)->getResourceUsage() != RESOURCEUSAGE_BONUS)
		{
			return;
		}
	}

	// celtic rule: if this is a forest tile next to a city, do not improve this tile with a normal improvement
	if (m_pPlayer->GetPlayerTraits()->IsFaithFromUnimprovedForest() && eExistingImprovement == NO_IMPROVEMENT)
	{
		CvCity* pNextCity = pPlot->GetAdjacentCity();
		if (pNextCity && pNextCity->getOwner() == m_pPlayer->GetID())
		{
			if (pPlot->getFeatureType() == FEATURE_FOREST)
			{
				return;
			}
		}
	}

	CvCity* pCity = GetWorkingCity(pPlot);
	if(!pCity)
	{
		return;
	}

	// A pillaged improvement can be repaired through any build that defines it, including
	// builds this player could not start from scratch (captured or obsolete improvements).
	// Walk that build too when the plot independent pre-filter dropped it, otherwise the plot
	// would stay pillaged (special improvements cannot be replaced by another improvement).
	std::vector<BuildTypes> aPillagedSourceBuilds;
	const std::vector<BuildTypes>* pBuildsToWalk = &aUnitBuilds;
	if(pPlot->IsImprovementPillaged() && eExistingImprovement != NO_IMPROVEMENT)
	{
		const BuildTypes eSourceBuild = GetBuildTypeFromImprovement(eExistingImprovement);
		if(eSourceBuild != NO_BUILD && std::find(aUnitBuilds.begin(), aUnitBuilds.end(), eSourceBuild) == aUnitBuilds.end())
		{
			aPillagedSourceBuilds = aUnitBuilds;
			aPillagedSourceBuilds.push_back(eSourceBuild);
			pBuildsToWalk = &aPillagedSourceBuilds;
		}
	}

	// loop through the build types to find one that we can use
	BuildTypes eOriginalBuildType;
	for (BuildTypes eBuild : *pBuildsToWalk)
	{
		eOriginalBuildType = eBuild;
		CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
		if (pkBuild == NULL)
		{
			continue;
		}

		ImprovementTypes eImprovement = (ImprovementTypes)pkBuild->getImprovement();
		if (eImprovement == NO_IMPROVEMENT)
		{
			continue;
		}

		CvImprovementEntry* pImprovement = GC.getImprovementInfo(eImprovement);

		// Network sites are selected as complete projects, not isolated tile upgrades.
		if(pImprovement && pImprovement->GetRiverWaterwork() &&
			(!m_pPlayer->isHuman() || (pImprovement->GetRiverWaterwork()==RiverAI::Canal && !pPlot->isCanal()))) continue;
		if(pPlot->isCanal() && eImprovement!=pPlot->getImprovementType()) continue;

		// if this improvement has a defense modifier, ignore it for now
		//if(pImprovement->GetDefenseModifier() > 0)
		//{
		//	continue;
		//}

		// for bonus resources, check to see if this is the improvement that connects it
		if (eResource != NO_RESOURCE)
		{
			if (!pImprovement->IsImprovementResourceTrade(eResource))
			{
				if (m_bLogging) {
					CvString strTemp;
					strTemp.Format("Weight,!pImprovement->IsImprovementResourceTrade(eResource),%s,%i,,,%i, %i", GC.getBuildInfo(eBuild)->GetType(), eResource, pPlot->getX(), pPlot->getY());
					LogInfo(strTemp, m_pPlayer);
				}
				continue;
			}
		}

		if (eImprovement == pPlot->getImprovementType())
		{
			if (pPlot->IsImprovementPillaged())
			{
				eBuild = m_eRepairBuild;
			}
			else
			{
				if (m_bLogging) {
					CvString strTemp;
					strTemp.Format("Weight,eImprovement == pPlot->getImprovementType(),%s,%i,,,%i, %i", GC.getBuildInfo(eBuild)->GetType(), eImprovement, pPlot->getX(), pPlot->getY());
					LogInfo(strTemp, m_pPlayer);
				}
				continue;
			}
		}
		else
		{
			// Do we have a special improvement here? (great person improvement, gifted improvement from major civ)
			if (eExistingImprovement != NO_IMPROVEMENT)
			{
				if (pPlot->HasSpecialImprovement() || GET_PLAYER(pUnit->getOwner()).isOption(PLAYEROPTION_SAFE_AUTOMATION))
				{
					if (m_bLogging) {
						CvString strTemp;
						strTemp.Format("Weight,Improvement Type Blocked by Special Improvement,%s,,,,%i, %i", GC.getBuildInfo(eBuild)->GetType(), pPlot->getX(), pPlot->getY());
						LogInfo(strTemp, m_pPlayer);
					}
					continue;
				}
			}
		}

		// Only check to make sure our unit can build this after possibly switching this to a repair build in the block of code above
		if (!pUnit->canBuild(pPlot, eBuild))
		{
			if (m_bLogging) {
				CvString strTemp;
				strTemp.Format("Weight,!pUnit->canBuild(),%s,,,,%i, %i", GC.getBuildInfo(eBuild)->GetType(), pPlot->getX(), pPlot->getY());
				LogInfo(strTemp, m_pPlayer);
			}
			continue;
		}

		bool bWillRemoveForestOrJungle = false;
		FeatureTypes eFeature = pPlot->getFeatureType();
		if (eFeature == FEATURE_FOREST || eFeature == FEATURE_JUNGLE)
		{
			if (pkBuild->isFeatureRemove(eFeature))
			{
				bWillRemoveForestOrJungle = true;
			}
		}

		// special case for Dutch
		if (m_bKeepMarshes && eFeature == FEATURE_MARSH)
		{
			if (pkBuild->isFeatureRemove(FEATURE_MARSH))
			{
				if (m_bLogging) {
					CvString strTemp;
					strTemp.Format("Weight,Marsh Remove,%s,,,,%i, %i", GC.getBuildInfo(eBuild)->GetType(), pPlot->getX(), pPlot->getY());
					LogInfo(strTemp, m_pPlayer);
				}
				continue;
			}
		}

		// special case for Brazil
		if (m_bKeepJungle && eFeature == FEATURE_JUNGLE)
		{
			if (pkBuild->isFeatureRemove(FEATURE_JUNGLE))
			{
				if (m_bLogging) {
					CvString strTemp;
					strTemp.Format("Weight,Jungle Remove,%s,,,,%i, %i", GC.getBuildInfo(eBuild)->GetType(), pPlot->getX(), pPlot->getY());
					LogInfo(strTemp, m_pPlayer);
				}
				if (pPlot->getResourceType(m_pPlayer->getTeam()) == NO_RESOURCE)
				{
					continue;
				}
			}
		}

		if(m_bKeepForest && eFeature == FEATURE_FOREST)
		{
			if (pkBuild->isFeatureRemove(FEATURE_FOREST))
			{
				if (m_bLogging) {
					CvString strTemp;
					strTemp.Format("Weight,Forest Remove,%s,,,,%i, %i", GC.getBuildInfo(eBuild)->GetType(), pPlot->getX(), pPlot->getY());
					LogInfo(strTemp, m_pPlayer);
				}
				if (pPlot->getResourceType(m_pPlayer->getTeam()) == NO_RESOURCE)
				{
					continue;
				}
			}
		}

		if(eFeature != NO_FEATURE && m_vKeepAdjacentFeatures[eFeature] && pkBuild->isFeatureRemove(eFeature))
		{
			if (pPlot->GetAdjacentCity())
			{
				if (m_bLogging) {
					CvString strTemp;
					strTemp.Format("Weight,Adjacent City Features Remove,%s,,,,%i, %i", GC.getBuildInfo(eBuild)->GetType(), pPlot->getX(), pPlot->getY());
					LogInfo(strTemp, m_pPlayer);
				}
				if (pPlot->getResourceType(m_pPlayer->getTeam()) == NO_RESOURCE)
				{
					continue;
				}
			}
		}

		if (GET_PLAYER(pUnit->getOwner()).isOption(PLAYEROPTION_LEAVE_FORESTS))
		{
			if (eFeature != NO_FEATURE)
			{
				if (pkBuild->isFeatureRemove(eFeature))
				{
					if (m_bLogging) {
						CvString strTemp;
						strTemp.Format("Weight,Keep Forests,%s,,,,%i, %i", GC.getBuildInfo(eBuild)->GetType(), pPlot->getX(), pPlot->getY());
						LogInfo(strTemp, m_pPlayer);
					}
					continue;
				}
			}
		}

		int iBuildCost = 0;
		int iScore = GetCachedPlotScore(pPlot, eBuild, eImprovement, eExistingImprovement, &iBuildCost);
		//if this plot already has a improvement, reduce the iScore
		if (eExistingImprovement != NO_IMPROVEMENT) iScore -= 150;
		if (pkBuild->isFeatureRemove(FEATURE_ICE)) iScore += 600;

		// if we're going backward, bail out!
		if (iScore <= 0)
		{
			if (m_bLogging) {
				CvString strTemp;
				strTemp.Format("Weight,Negative Score,%s,%i,,,%i, %i", GC.getBuildInfo(eBuild)->GetType(), iScore, pPlot->getX(), pPlot->getY());
				LogInfo(strTemp, m_pPlayer);
			}
			continue;
		}

		BuilderDirective::BuilderDirectiveType eDirectiveType = BuilderDirective::BUILD_IMPROVEMENT;
		int iWeight = GC.getBUILDER_TASKING_BASELINE_BUILD_IMPROVEMENTS();
		if (eBuild == m_eRepairBuild)
		{
			eDirectiveType = BuilderDirective::REPAIR;
			iWeight = GC.getBUILDER_TASKING_BASELINE_REPAIR();
		}

		min(iScore, 0x7FFF);

		iWeight = GetBuildCostWeight(iWeight, iBuildCost);
		int iBuildTimeWeight = GetBuildTimeWeight(pUnit, pPlot, eBuild, DoesBuildHelpRush(pUnit, pPlot, eBuild), iMoveTurnsAway);
		iWeight += iBuildTimeWeight;
		iWeight *= iScore;

		if(m_pPlayer->GetPlayerTraits()->IsMoveFriendlyWoodsAsRoad() && bWillRemoveForestOrJungle)
		{
			iWeight = iWeight / 4;
		}

		iWeight = CorrectWeight(iWeight);

		BuilderDirective directive;

		directive.m_eDirective = eDirectiveType;
		directive.m_eBuild = eBuild;
		directive.m_eResource = NO_RESOURCE;
		directive.m_sX = pPlot->getX();
		directive.m_sY = pPlot->getY();
		directive.m_sMoveTurnsAway = iMoveTurnsAway;

		if(m_bLogging)
		{
			CvString strTemp;
			strTemp.Format("Weight,Directive Score Added,%s,,,,%i, %i, %i, %d", GC.getBuildInfo(eBuild)->GetType(), directive.m_sX, directive.m_sY, directive.m_sMoveTurnsAway, iWeight);
			LogInfo(strTemp, m_pPlayer);
		}

		m_aDirectives.push_back(directive, iWeight);
	}
}

/// Adds a directive if the unit can construct a road in the plot
void CvBuilderTaskingAI::AddRouteDirectives(CvUnit* pUnit, CvPlot* pPlot, int iMoveTurnsAway)
{
	RouteTypes eBestRouteType = m_pPlayer->getBestRoute();

	// if the player can't build a route, bail out!
	if(eBestRouteType == NO_ROUTE)
	{
		return;
	}

	if(pPlot->isGreatRiverWater() || pPlot->networkRoute(m_pPlayer->getTeam()) == eBestRouteType)
	{
		return;
	}

	// the plot was not flagged this turn, so ignore
	bool bShouldRoadThisTile = (pPlot->GetBuilderAIScratchPadTurn() == GC.getGame().getGameTurn()) && (pPlot->GetBuilderAIScratchPadPlayer() == pUnit->getOwner());
	if(!bShouldRoadThisTile)
	{
		return;
	}

	// find the route build
	BuildTypes eRouteBuild = NO_BUILD;
	if(pPlot->IsRoutePillaged())
	{
		eRouteBuild = m_eRepairBuild;
	}
	else
	{
		RouteTypes eRoute = pPlot->GetBuilderAIScratchPadRoute();
		for(int i = 0; i < GC.getNumBuildInfos(); i++)
		{
			BuildTypes eBuild = (BuildTypes)i;
			CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
			if(pkBuild && pkBuild->getRoute() == eRoute)
			{
				eRouteBuild = eBuild;
				break;
			}
		}
	}

	if(eRouteBuild == NO_BUILD)
	{
		return;
	}

	CvUnitEntry& kUnitInfo = pUnit->getUnitInfo();
	if(!kUnitInfo.GetBuilds(eRouteBuild))
	{
		return;
	}

	if(GET_PLAYER(pUnit->getOwner()).isOption(PLAYEROPTION_LEAVE_FORESTS))
	{
		FeatureTypes eFeature = pPlot->getFeatureType();
		if(eFeature != NO_FEATURE)
		{
			CvBuildInfo* pkBuild = GC.getBuildInfo(eRouteBuild);
			if(pkBuild && pkBuild->isFeatureRemove(eFeature))
			{
				return;
			}
		}
	}

	int iWeight = GC.getBUILDER_TASKING_BASELINE_BUILD_ROUTES();
	BuilderDirective::BuilderDirectiveType eDirectiveType = BuilderDirective::BUILD_ROUTE;
	if(eRouteBuild == m_eRepairBuild)
	{
		iWeight = GC.getBUILDER_TASKING_BASELINE_REPAIR();
		eDirectiveType = BuilderDirective::REPAIR;
	}

	// int iTurnsAway = FindTurnsAway(pUnit, pPlot);
	iWeight = iWeight / (iMoveTurnsAway/*iTurnsAway*/ + 1);
	iWeight = GetBuildCostWeight(iWeight, pPlot, eRouteBuild);
	iWeight += GetBuildTimeWeight(pUnit, pPlot, eRouteBuild, false, iMoveTurnsAway);
	iWeight *= pPlot->GetBuilderAIScratchPadValue();
	iWeight = CorrectWeight(iWeight);

	BuilderDirective directive;
	directive.m_eDirective = eDirectiveType;
	directive.m_eBuild = eRouteBuild;
	directive.m_eResource = NO_RESOURCE;
	directive.m_sX = pPlot->getX();
	directive.m_sY = pPlot->getY();
	directive.m_sMoveTurnsAway = iMoveTurnsAway;

	if(m_bLogging)
	{
		CvString strTemp;
		strTemp.Format("AddRouteDirectives, adding, x: %d y: %d, Weight, %d", pPlot->getX(), pPlot->getY(), iWeight);
		LogInfo(strTemp, m_pPlayer);
	}

	m_aDirectives.push_back(directive, iWeight);
}

/// Determines if the builder should "chop" the feature in the tile
void CvBuilderTaskingAI::AddChopDirectives(CvUnit* pUnit, CvPlot* pPlot, int iMoveTurnsAway, const std::vector<BuildTypes>& aUnitBuilds)
{
	// if it's not within a city radius
	if(!pPlot->isWithinTeamCityRadius(pUnit->getTeam()))
	{
		return;
	}

	if(pPlot->getImprovementType() != NO_IMPROVEMENT)
	{
		return;
	}

	if(GET_PLAYER(pUnit->getOwner()).isOption(PLAYEROPTION_LEAVE_FORESTS))
	{
		return;
	}

	// check to see if a resource is here. If so, bail out!
	ResourceTypes eResource = pPlot->getResourceType(m_pPlayer->getTeam());
	if(eResource != NO_RESOURCE)
	{
		return;
	}

	CvCity* pCity = GetWorkingCity(pPlot);
	if(!pCity)
	{
		return;
	}

	if(pCity->GetCityCitizens()->IsWorkingPlot(pPlot))
	{
		return;
	}

	FeatureTypes eFeature = pPlot->getFeatureType();
	if(eFeature == NO_FEATURE)
	{
		// no feature in this tile, so bail
		return;
	}

	// celtic rule: if this is a forest tile next to a city, do not chop the trees
	if (m_pPlayer->GetPlayerTraits()->IsFaithFromUnimprovedForest())
	{
		CvCity* pAdjacentCity = pPlot->GetAdjacentCity();
		if (pAdjacentCity && pAdjacentCity->getOwner() == m_pPlayer->GetID())
		{
			if (eFeature == FEATURE_FOREST)
			{
				return;
			}
		}
	}

	BuildTypes eChopBuild = NO_BUILD;
	for(BuildTypes eBuild : aUnitBuilds)
	{
		CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
		if(NULL != pkBuild && pkBuild->getImprovement() == NO_IMPROVEMENT && pkBuild->isFeatureRemove(eFeature) && pkBuild->getFeatureProduction(eFeature) > 0 && pUnit->canBuild(pPlot, eBuild))
		{
			eChopBuild = eBuild;
			break;
		}
	}

	if(eChopBuild == NO_BUILD)
	{
		// we couldn't find a build that removed the feature without a production benefit
		return;
	}

	pCity = NULL;
	int iProduction = pPlot->getFeatureProduction(eChopBuild, pUnit->getOwner(), &pCity);

	if(!DoesBuildHelpRush(pUnit, pPlot, eChopBuild))
	{
		return;
	}

	int iWeight = GC.getBUILDER_TASKING_BASELINE_REPAIR();
	//int iTurnsAway = FindTurnsAway(pUnit, pPlot);
	iWeight = iWeight / (iMoveTurnsAway/*iTurnsAway*/ + 1);
	iWeight = GetBuildCostWeight(iWeight, pPlot, eChopBuild);
	int iBuildTimeWeight = GetBuildTimeWeight(pUnit, pPlot, eChopBuild, false, iMoveTurnsAway);
	iWeight += iBuildTimeWeight;
	iWeight *= iProduction; // times the amount that the plot produces from the chopping

	int iYieldDifferenceWeight = 0;
	CvFlavorManager* pFlavorManager = m_pPlayer->GetFlavorManager();
	for(uint ui = 0; ui < NUM_YIELD_TYPES; ui++)
	{
		// calculate natural yields
		int iPreviousYield = pPlot->calculateNatureYield((YieldTypes)ui, m_pPlayer->getTeam());
		int iNewYield = pPlot->calculateNatureYield((YieldTypes)ui, m_pPlayer->getTeam(), true /*bIgnoreFeature*/);
		int iDeltaYield = iNewYield - iPreviousYield;

		if(iDeltaYield == 0)
		{
			continue;
		}

		for(int iFlavorLoop = 0; iFlavorLoop < GC.getNumFlavorTypes(); iFlavorLoop++)
		{
			switch(ui)
			{
			case YIELD_FOOD:
				if(GC.getFlavorTypes((FlavorTypes)iFlavorLoop) == "FLAVOR_GROWTH")
				{
					iYieldDifferenceWeight += iDeltaYield * pFlavorManager->GetPersonalityIndividualFlavor((FlavorTypes)iFlavorLoop) * GC.getBUILDER_TASKING_PLOT_EVAL_MULTIPLIER_FOOD();
				}
				break;
			case YIELD_PRODUCTION:
				if(GC.getFlavorTypes((FlavorTypes)iFlavorLoop) == "FLAVOR_PRODUCTION")
				{
					iYieldDifferenceWeight += iDeltaYield * pFlavorManager->GetPersonalityIndividualFlavor((FlavorTypes)iFlavorLoop) * GC.getBUILDER_TASKING_PLOT_EVAL_MULTIPLIER_PRODUCTION();
				}
				break;
			case YIELD_GOLD:
				if(GC.getFlavorTypes((FlavorTypes)iFlavorLoop) == "FLAVOR_GOLD")
				{
					iYieldDifferenceWeight += iDeltaYield * pFlavorManager->GetPersonalityIndividualFlavor((FlavorTypes)iFlavorLoop) * GC.getBUILDER_TASKING_PLOT_EVAL_MULTIPLIER_GOLD();
				}
				break;
			case YIELD_SCIENCE:
				if(GC.getFlavorTypes((FlavorTypes)iFlavorLoop) == "FLAVOR_SCIENCE")
				{
					iYieldDifferenceWeight += iDeltaYield * pFlavorManager->GetPersonalityIndividualFlavor((FlavorTypes)iFlavorLoop) * GC.getBUILDER_TASKING_PLOT_EVAL_MULTIPLIER_SCIENCE();
				}
				break;
			case YIELD_CULTURE:
				if(GC.getFlavorTypes((FlavorTypes)iFlavorLoop) == "FLAVOR_CULTURE")
				{
					iYieldDifferenceWeight += iDeltaYield * pFlavorManager->GetPersonalityIndividualFlavor((FlavorTypes)iFlavorLoop) * GC.getBUILDER_TASKING_PLOT_EVAL_MULTIPLIER_CULTURE();
				}
				break;
			case YIELD_FAITH:
				break;
			case YIELD_TOURISM:
				break;
			case YIELD_GOLDEN_AGE_POINTS:
				break;

#if defined(MOD_API_UNIFIED_YIELDS_MORE)
			case YIELD_HEALTH:
				iYieldDifferenceWeight += iDeltaYield * GC.getAI_CITIZEN_VALUE_HEALTH() * 2;
				break;
			case YIELD_DISEASE:
				iYieldDifferenceWeight -= iDeltaYield * GC.getAI_CITIZEN_VALUE_HEALTH() * 2;
				break;
			case YIELD_GREAT_GENERAL_POINTS:
			case YIELD_GREAT_ADMIRAL_POINTS:
			case YIELD_CRIME:
			case YIELD_LOYALTY:
			case YIELD_SOVEREIGNTY:
			case YIELD_VIOLENCE:
			case YIELD_HERESY:
				break;
#endif
			}
		}
	}

	// if we are going backwards, bail
	if(iYieldDifferenceWeight < 0)
	{
		return;
	}

	iWeight += iYieldDifferenceWeight;

	if (m_pPlayer->GetPlayerTraits()->IsMoveFriendlyWoodsAsRoad() && (eFeature == FEATURE_FOREST || eFeature == FEATURE_JUNGLE))
	{
		iWeight = iWeight / 4;
	}
	if (m_pPlayer->GetPlayerTraits()->IsFaithFromUnimprovedForest() && eFeature == FEATURE_FOREST)
	{
		iWeight = iWeight / 4;
	}
	// this doesn't actually help them, but adds some historical flavor
	if (m_pPlayer->GetPlayerTraits()->IsEmbarkedAllWater() && (eFeature == FEATURE_FOREST || eFeature == FEATURE_JUNGLE))
	{
		iWeight = iWeight * 2;
	}

	iWeight = CorrectWeight(iWeight);

	if(iWeight > 0)
	{
		BuilderDirective directive;
		directive.m_eDirective = BuilderDirective::CHOP;
		directive.m_eBuild = eChopBuild;
		directive.m_eResource = NO_RESOURCE;
		directive.m_sX = pPlot->getX();
		directive.m_sY = pPlot->getY();
		//directive.m_iGoldCost = m_pPlayer->getBuildCost(pPlot, eChopBuild);
		directive.m_sMoveTurnsAway = iMoveTurnsAway;

		if(m_bLogging)
		{
			CvString strTemp;
			strTemp.Format("BuildTimeWeight, %d, Weight, %d", iBuildTimeWeight, iWeight);
			LogInfo(strTemp, m_pPlayer);
		}

		m_aDirectives.push_back(directive, iWeight);
	}
	else
	{
		if(m_bLogging)
		{
			LogInfo("Add chop directives, Weight is zero!", m_pPlayer);
		}
	}
}

void CvBuilderTaskingAI::AddRemoveUselessRoadDirectives(CvUnit* pUnit, CvPlot* pPlot, int iMoveTurnsAway, const std::vector<BuildTypes>& aUnitBuilds)
{
	// if it's not within a city radius
	if(!pPlot->isWithinTeamCityRadius(pUnit->getTeam()))
	{
		return;
	}

	// don't try to remove the route under the city
	if(pPlot->isCity())
	{
		return;
	}

	// nothing here to remove
	if(pPlot->getRouteType() == NO_ROUTE)
	{
		return;
	}

	// flagged this turn means this is a valid route plot
	if(pPlot->GetBuilderAIScratchPadTurn() == GC.getGame().getGameTurn() && pPlot->GetBuilderAIScratchPadPlayer() == pUnit->getOwner())
	{
		return;
	}

	BuildTypes eRemoveRouteBuild = NO_BUILD;
	for(BuildTypes eBuild : aUnitBuilds)
	{
		CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
		if(NULL != pkBuild && pkBuild->IsRemoveRoute() && pUnit->canBuild(pPlot, eBuild))
		{
			eRemoveRouteBuild = eBuild;
			break;
		}
	}


	if(eRemoveRouteBuild == NO_BUILD)
	{
		return;
	}

	// evaluate if removing the road helps anything
	ImprovementTypes eImprovement = pPlot->getImprovementType();
	BuildTypes eBuild = NO_BUILD;
	if(eImprovement != NO_IMPROVEMENT)
	{
		eBuild = GetBuildTypeFromImprovement(eImprovement);
	}

	//int iWeight = GetWeightFromPlotYields(m_pPlayer, pPlot, eBuild, NULL, NO_YIELD, 100, NO_ROUTE) - GetWeightFromPlotYields(m_pPlayer, pPlot, eBuild, NULL, NO_YIELD, 10);
	int iWeight = 0;
	iWeight = CorrectWeight(iWeight);

	if(iWeight > 0)
	{
		BuilderDirective directive;
		directive.m_eDirective = BuilderDirective::REMOVE_ROAD;
		directive.m_eBuild = eRemoveRouteBuild;
		directive.m_eResource = NO_RESOURCE;
		directive.m_sX = pPlot->getX();
		directive.m_sY = pPlot->getY();
		directive.m_sMoveTurnsAway = iMoveTurnsAway;

		m_aDirectives.push_back(directive, iWeight);
	}

}

// Everything means less than zero, hey
void CvBuilderTaskingAI::AddScrubFalloutDirectives(CvUnit* pUnit, CvPlot* pPlot, int iMoveTurnsAway)
{
	if(m_eFalloutFeature == NO_FEATURE || m_eFalloutRemove == NO_BUILD)
	{
		return;
	}

	CvCity* pCity = GetWorkingCity(pPlot);
	if(!pCity)
	{
		return;
	}

	if(pPlot->getFeatureType() == m_eFalloutFeature && pUnit->canBuild(pPlot, m_eFalloutRemove))
	{
		int iWeight = GC.getBUILDER_TASKING_BASELINE_SCRUB_FALLOUT();
		//int iTurnsAway = FindTurnsAway(pUnit, pPlot);
		iWeight = iWeight / (iMoveTurnsAway/*iTurnsAway*/ + 1);
		iWeight = GetBuildCostWeight(iWeight, pPlot, m_eFalloutRemove);
		int iBuildTimeWeight = GetBuildTimeWeight(pUnit, pPlot, m_eFalloutRemove, false, iMoveTurnsAway);
		iWeight += iBuildTimeWeight;

		BuilderDirective directive;
		directive.m_eDirective = BuilderDirective::CHOP;
		directive.m_eBuild = m_eFalloutRemove;
		directive.m_eResource = NO_RESOURCE;
		directive.m_sX = pPlot->getX();
		directive.m_sY = pPlot->getY();
		directive.m_sMoveTurnsAway = iMoveTurnsAway;
		m_aDirectives.push_back(directive, iWeight);
	}
}


/// Evaluates all the circumstances to determine if the builder can and should evaluate the given plot
bool CvBuilderTaskingAI::ShouldBuilderConsiderPlot(CvUnit* pUnit, CvPlot* pPlot, const std::tr1::unordered_set<int>& missionPlots)
{
	// can't build on plots others own (unless inside a minor)
	PlayerTypes eOwner = pPlot->getOwner();
	if(eOwner != NO_PLAYER && eOwner != m_pPlayer->GetID() && !GET_PLAYER(eOwner).isMinorCiv())
	{
		return false;
	}
	
	// workers should not be able to work in plots that do not match their default domain
	switch(pUnit->getDomainType())
	{
	case DOMAIN_LAND:
		// As embarked workers can now build fishing boats, we need to consider plots adjacent to land
		// For SP, we only use workers
		if(!MOD_SP_SMART_AI && pPlot->isWater() && !pPlot->isAdjacentToLand())
		{
			return false;
		}
		break;
	case DOMAIN_SEA:
		if(!pPlot->isWater())
		{
			return false;
		}
		break;
	default:
		break;
	}

	// need more planning for amphibious units
	// we should include here the ability for work boats to cross to other areas with cities
	if(pPlot->area() != pUnit->area())
	{
		bool bCanCrossToNewArea = false;

		if(pUnit->getDomainType() == DOMAIN_SEA)
		{
			if(pPlot->isAdjacentToArea(pUnit->area()))
			{
				bCanCrossToNewArea = true;
			}
		}
		else
		{
			if(pUnit->CanEverEmbark())
			{
				bCanCrossToNewArea = true;
			}
		}

		if(!bCanCrossToNewArea)
		{
			if(m_bLogging)
			{
				CvString strLog;
				strLog.Format("unitx: %d unity: %d, plotx: %d ploty: %d, plot area: %d, unit area: %d,,Plot areas don't match and can't embark", pUnit->getX(), pUnit->getY(), pPlot->getX(), pPlot->getY(), pPlot->area(), pUnit->area());
				if(pPlot->isWater() == pUnit->plot()->isWater())
				{
					strLog += ",This is weird";
				}
				else
				{
					strLog += ",This is normal";
				}
				LogInfo(strLog, m_pPlayer);
			}
			return false;
		}
	}

	// check to see if someone already has a mission here
	if(pUnit->GetMissionAIPlot() != pPlot)
	{
		if(missionPlots.find(pPlot->GetPlotIndex()) != missionPlots.end())
		{
			if(m_bLogging)
			{
				CvString strLog;
				strLog.Format("x: %d y: %d,,Somebody has a mission here, ", pPlot->getX(), pPlot->getY());
				LogInfo(strLog, m_pPlayer, true);
			}

			return false;
		}
	}

#if defined(MOD_GLOBAL_STACKING_RULES)
	if(!pUnit->atPlot(*pPlot) && pPlot->getNumFriendlyUnitsOfType(pUnit) >= pPlot->getUnitLimit())
#else
	if(!pUnit->atPlot(*pPlot) && pPlot->getNumFriendlyUnitsOfType(pUnit) >= GC.getPLOT_UNIT_LIMIT())
#endif
	{
		if(m_bLogging)
		{
			CvString strLog;
			strLog.Format("plotX: %d plotY: %d,, this tile is full with another unit. bailing!", pPlot->getX(), pPlot->getY());
			LogInfo(strLog, m_pPlayer, true);
		}

		return false;
	}

	return true;
}

/// Determines if the builder can get to the plot. Returns -1 if no path can be found, otherwise it returns the # of turns to get there
int CvBuilderTaskingAI::FindTurnsAway(CvUnit* pUnit, CvPlot* pPlot, bool bLimit)
{
	// If this plot is far away, we'll just use its distance as an estimate of the time to get there (to avoid hitting the path finder)
	// We'll be sure to check later to make sure we have a real path before we execute this
	if(pUnit->getDomainType() == DOMAIN_LAND && pUnit->plot()->area() != pPlot->area() && !pUnit->CanEverEmbark())
	{
		return -1;
	}

	int iPlotDistance = plotDistance(pUnit->getX(), pUnit->getY(), pPlot->getX(), pPlot->getY());

#if defined(MOD_UNITS_LOCAL_WORKERS) || defined(MOD_AI_SECONDARY_WORKERS)
	if (bLimit) {
		int iLimit = iPlotDistance;
		
#if defined(MOD_UNITS_LOCAL_WORKERS)
		if (MOD_UNITS_LOCAL_WORKERS) {
			iLimit = (pUnit->getDomainType() == DOMAIN_SEA) ? gCustomMods.getOption("UNITS_LOCAL_WORKERS_WATERLIMIT", 10) : gCustomMods.getOption("UNITS_LOCAL_WORKERS_LANDLIMIT", 10);
		}
#endif

#if defined(MOD_AI_SECONDARY_WORKERS)
		if (MOD_AI_SECONDARY_WORKERS && pUnit->IsCombatUnit()) {
			iLimit = gCustomMods.getOption("UNITS_LOCAL_WORKERS_COMBATLIMIT", 3);
		}
#endif

		if (iPlotDistance > iLimit) {
			return -1;
		}
	}
#endif

#if 1
	// Always return the raw distance
	return iPlotDistance;
#else
	if(iPlotDistance >= GC.getAI_HOMELAND_ESTIMATE_TURNS_DISTANCE())
	{
		return iPlotDistance;
	}
	else
	{
		int iResult = TurnsToReachTarget(pUnit, pPlot);
		if(iResult == MAX_INT)
		{
			return -1;
		}

		return iResult;
	}
#endif
}

/// Get the weight determined by the cost of building the item
int CvBuilderTaskingAI::GetBuildCostWeight(int iWeight, int iBuildCost)
{
	if(iBuildCost > 0)
	{
		iWeight = (iWeight * 100) / iBuildCost;
	}
	else
	{
		//if (m_bLogging)
		//{
		//	LogInfo("Build cost is zero", m_pPlayer);
		//}
		iWeight = (iWeight * 100);
	}
	return iWeight;
}

/// Get the weight determined by the cost of building the item
int CvBuilderTaskingAI::GetBuildCostWeight(int iWeight, CvPlot* pPlot, BuildTypes eBuild)
{
	return GetBuildCostWeight(iWeight, m_pPlayer->getBuildCost(pPlot, eBuild));
}

/// Get the weight determined by the building time of the item
int CvBuilderTaskingAI::GetBuildTimeWeight(CvUnit* pUnit, CvPlot* pPlot, BuildTypes eBuild, bool bIgnoreFeatureTime, int iAdditionalTime)
{
	// if we need to repair this plot, replace the build with a repair build
	if((GC.getBuildInfo(eBuild)->getImprovement() != NO_IMPROVEMENT && pPlot->IsImprovementPillaged()) || (GC.getBuildInfo(eBuild)->getRoute() != NO_ROUTE && pPlot->IsRoutePillaged()))
	{
		// find a repair directive to replace
		// find the repair build
		eBuild = m_eRepairBuild;
	}

	int iBuildTimeNormal = pPlot->getBuildTime(eBuild, m_pPlayer->GetID());
	int iBuildTurnsLeft = pPlot->getBuildTurnsLeft(eBuild, m_pPlayer->GetID(), pUnit->workRate(true, eBuild), pUnit->workRate(true, eBuild));
	int iBuildTime = min(iBuildTimeNormal, iBuildTurnsLeft);
	if(bIgnoreFeatureTime)
	{
		if(pPlot->getFeatureType() != NO_FEATURE)
		{
			iBuildTime -= GC.getBuildInfo(eBuild)->getFeatureTime(pPlot->getFeatureType());
		}
	}
	iBuildTime += iAdditionalTime;

	if(iBuildTime <= 0)
	{
		iBuildTime = 1;
	}
	return 10000 / iBuildTime;
}

/// Return the weight of this resource
int CvBuilderTaskingAI::GetResourceWeight(ResourceTypes eResource, ImprovementTypes eImprovement, int iQuantity)
{
	int iWeight = 0;
	CvResourceInfo* pkResource = GC.getResourceInfo(eResource);
	if(pkResource == NULL)
	{
		return 0;
	}

	for(int i = 0; i < GC.getNumFlavorTypes(); i++)
	{
		int iResourceFlavor = pkResource->getFlavorValue((FlavorTypes)i);
		int iPersonalityFlavorValue = m_pPlayer->GetFlavorManager()->GetPersonalityIndividualFlavor((FlavorTypes)i);
		int iResult = iResourceFlavor * iPersonalityFlavorValue;

		if(iResult > 0)
		{
			iWeight += iResult;
		}

		int iImprovementFlavor = 1;
		if(eImprovement != NO_IMPROVEMENT)
		{
			iImprovementFlavor = GC.getImprovementInfo(eImprovement)->GetFlavorValue(i);
		}

		int iUsableByCityWeight = iPersonalityFlavorValue * iImprovementFlavor;
		if(iUsableByCityWeight > 0)
		{
			iWeight += iUsableByCityWeight;
		}
	}

	// if the empire is unhappy (or close to it) and this is a luxury resource the player doesn't have, provide a super bonus to getting it
	if(pkResource->getResourceUsage() == RESOURCEUSAGE_LUXURY)
	{
		int iModifier = GC.getBUILDER_TASKING_PLOT_EVAL_MULTIPLIER_LUXURY_RESOURCE() * pkResource->getHappiness();

		//if (m_pPlayer->IsEmpireUnhappy() || m_pPlayer->GetExcessHappiness() <= 2)
		//{
		//}
		if(m_pPlayer->getNumResourceAvailable(eResource) == 0)
		{
			// full bonus
		}
		else
		{
			iModifier = (iModifier * 3) / 4; // 3/4ths the awesome bonus, so that we pick up extra resources 
		}

		iWeight *= iModifier;
	}
	else if(pkResource->getResourceUsage() == RESOURCEUSAGE_STRATEGIC && pkResource->getTechCityTrade())
	{
		bool bHasTech = GET_TEAM(m_pPlayer->getTeam()).GetTeamTechs()->HasTech((TechTypes) pkResource->getTechCityTrade());
		if(bHasTech)
		{
			// measure quantity
			int iMultiplyingAmount = iQuantity * 200;

			// if we don't have any currently available
			if(m_pPlayer->getNumResourceAvailable(eResource) == 0)
			{
				// if we have some of the strategic resource, but all is used
				if(m_pPlayer->getNumResourceUsed(eResource) > 0)
				{
					iMultiplyingAmount *= 4;
				}
				else
				{
					// if we don't have any of it
					iMultiplyingAmount *= 4;
				}
			}

			iWeight *= iMultiplyingAmount;
		}
	}

	return iWeight;
}

/// Determine if an improvement will increase any of the outputs of the plot
bool CvBuilderTaskingAI::IsImprovementBeneficial(CvPlot* pPlot, const CvBuildInfo& kBuild, YieldTypes eYield, bool bIsBreakEvenOK)
{
	const ImprovementTypes eImprovement = (ImprovementTypes)kBuild.getImprovement();

	CvImprovementEntry* pkImprovementInfo = NULL;
	if(eImprovement != NO_IMPROVEMENT)
	{
		pkImprovementInfo = GC.getImprovementInfo(eImprovement);
	}
	CvAssert(pkImprovementInfo);

	//This can technically happen if a build as passed in that doesn't contain an improvement..
	//Returning false isn't the ideal error approach, but there's nothing better to do atm.
	if(pkImprovementInfo == NULL)
	{
		return false;
	}

	CvRouteInfo* pkPlotRouteInfo = NULL;
	if(pPlot->getRouteType() != NO_ROUTE)
	{
		pkPlotRouteInfo = GC.getRouteInfo(pPlot->getRouteType());
	}


	int aiNaturalYieldTypes[NUM_YIELD_TYPES];
	int aiImprovedYieldTypes[NUM_YIELD_TYPES];

	// hacky solution for the great artist's landmark.
	// if an improvement generates culture, then it is beneficial
	if(pkImprovementInfo->GetYieldChange(YIELD_CULTURE) > 0)
	{
		return true;
	}

	const FeatureTypes eFeature = pPlot->getFeatureType();
	bool bFeatureNeedsRemove = (eFeature != NO_FEATURE && kBuild.isFeatureRemove(eFeature));

	const ResourceTypes eResource = pPlot->getResourceType();
	bool bResourceNeedsRemove = (eResource != NO_RESOURCE && kBuild.isResourceRemove(eResource));

	for(uint ui = 0; ui < NUM_YIELD_TYPES; ui++)
	{
		// calculate natural yields
		aiNaturalYieldTypes[ui] = 0;
		aiNaturalYieldTypes[ui] = pPlot->calculateNatureYield((YieldTypes)ui, m_pPlayer->getTeam());

		// calculate improvement yields
		aiImprovedYieldTypes[ui] = 0;

		aiImprovedYieldTypes[ui] = pPlot->calculateNatureYield((YieldTypes)ui, m_pPlayer->getTeam(), bFeatureNeedsRemove, bResourceNeedsRemove);
		if(pkPlotRouteInfo)
		{
			aiImprovedYieldTypes[ui] += pkPlotRouteInfo->getYieldChange(ui);
		}
		aiImprovedYieldTypes[ui] += pPlot->calculateImprovementYieldChange(eImprovement, (YieldTypes)ui, m_pPlayer->GetID(), false /*bOptimal*/);
	}

	if(eYield == NO_YIELD)
	{
		// if any of the yields are increased from their natural state, then the improvement is considered a success
		for(uint ui = 0; ui < NUM_YIELD_TYPES; ui++)
		{
			if(bIsBreakEvenOK)
			{
				if(aiImprovedYieldTypes[ui] >= aiNaturalYieldTypes[ui])
				{
					return true;
				}
			}
			else
			{
				if(aiImprovedYieldTypes[ui] > aiNaturalYieldTypes[ui])
				{
					return true;
				}
			}
		}
	}
	else
	{
		if(bIsBreakEvenOK)
		{
			if(aiImprovedYieldTypes[eYield] >= aiNaturalYieldTypes[eYield])
			{
				return true;
			}
		}
		else
		{
			if(aiImprovedYieldTypes[eYield] > aiNaturalYieldTypes[eYield])
			{
				return true;
			}
		}
	}

	return false;
}

/// Get this city that can interact with this plot
CvCity* CvBuilderTaskingAI::GetWorkingCity(CvPlot* pPlot)
{
	CvCity* pCity = NULL;
	if(pPlot->getWorkingCity())
	{
		pCity = pPlot->getWorkingCity();
	}
	else
	{
		CvCity* pLoopCity;
		int iLoop;
		for(pLoopCity = m_pPlayer->firstCity(&iLoop); pLoopCity != NULL; pLoopCity = m_pPlayer->nextCity(&iLoop))
		{
			if(pLoopCity->GetCityCitizens()->IsCanWork(pPlot))
			{
				pCity = pLoopCity;
				break;
			}
		}
	}

	return pCity;
}

/// Does this city want to rush a unit?
bool CvBuilderTaskingAI::DoesBuildHelpRush(CvUnit* pUnit, CvPlot* pPlot, BuildTypes eBuild)
{
	CvCity* pCity = NULL;
	int iProduction = pPlot->getFeatureProduction(eBuild, pUnit->getOwner(), &pCity);
	if(iProduction <= 0)
	{
		return false;
	}

	if(!pCity)
	{
		// this chop does not benefit any city
		return false;
	}

	if(pCity->getOrderQueueLength() <= 0)
	{
		// nothing in the build queue
		return false;
	}

	if(!(pCity->getOrderFromQueue(0)->bRush))
	{
		// this order should not be rushed
		return false;
	}

	return true;
}

int CvBuilderTaskingAI::ScorePlot(ImprovementTypes eImprovement, ImprovementTypes eExistingImprovement)
{
	if(!m_pTargetPlot) return -1;

	CvCity* pCity = m_pTargetPlot->getWorkingCity();
	if(!pCity) return -1;

	CvCityStrategyAI* pCityStrategy = pCity->GetCityStrategyAI();
	if(!pCityStrategy) return -1;

	CvImprovementEntry* pImprovement = GC.getImprovementInfo(eImprovement);
	if(!pImprovement) return -1;

	int iScore = 0;
	bool bAnyNegativeMultiplier = false;

#if defined(MOD_API_VP_ADJACENT_YIELD_BOOST)
	// The bonus from the adjacent improvements only depends on this improvement and the
	// neighbouring plots, so collect it once for all the yields.
	int aiAdjacentImprovementYield[NUM_YIELD_TYPES];
	const bool bAdjacentYieldBoost = (m_pTargetPlot->calcAdjacentImprovementYieldForAllYields(eImprovement, aiAdjacentImprovementYield) != 0);
#endif

	YieldTypes eFocusYield = pCityStrategy->GetFocusYield();
	for(uint ui = 0; ui < NUM_YIELD_TYPES; ui++)
	{
		YieldTypes eYield = (YieldTypes) ui;
		int iMultiplier = pCityStrategy->GetYieldDeltaTimes100(eYield);
		int iAbsMultiplier = abs(iMultiplier);
		int iYieldDelta = m_aiProjectedPlotYields[ui] - m_aiCurrentPlotYields[ui];

#if defined(MOD_API_UNIFIED_YIELDS_MORE)
		if(eYield == YIELD_HEALTH || eYield == YIELD_DISEASE)
		{
			// Health is useful and Disease is harmful: reward raising Health and lowering Disease.
			int iHealthDelta = (eYield == YIELD_DISEASE) ? (m_aiCurrentPlotYields[ui] - m_aiProjectedPlotYields[ui]) : iYieldDelta;
			if(iHealthDelta != 0)
			{
				int iHealthWeight = max(abs(iMultiplier), 200);
				iScore += iHealthDelta * iHealthWeight;
			}
			continue;
		}
#endif

		// the multiplier being lower than zero means that we need more of this resource
		if(iMultiplier < 0)
		{
			bAnyNegativeMultiplier = true;
			if(iYieldDelta > 0)  // this would be an improvement to the yield
			{
				iScore += m_aiProjectedPlotYields[ui] * iAbsMultiplier;
			}
			else if(iYieldDelta < 0)  // the yield would go down
			{
				iScore += iYieldDelta * iAbsMultiplier;
			}
		}
		else
		{
			if(iYieldDelta >= 0)
			{
				iScore += m_aiProjectedPlotYields[ui]; // provide a nominal score to plots that improve anything
			}
			else if(iYieldDelta < 0)
			{
				iScore += iYieldDelta * iAbsMultiplier;
			}
		}

#if defined(MOD_API_VP_ADJACENT_YIELD_BOOST)
		if(bAdjacentYieldBoost)
		{
			iScore += (100 * aiAdjacentImprovementYield[ui]);
		}
#endif
	}

	if(!bAnyNegativeMultiplier && eFocusYield != NO_YIELD)
	{
		int iYieldDelta = m_aiProjectedPlotYields[eFocusYield] - m_aiCurrentPlotYields[eFocusYield];
		if(iYieldDelta > 0)
		{
			iScore += m_aiProjectedPlotYields[eFocusYield] * 100;
		}
	}

	//special define in XML
	iScore += pImprovement->GetExtraScore();
	if(m_bKeepJungle && pImprovement->GetNewFeature() == FEATURE_JUNGLE) iScore += 2 * pImprovement->GetExtraScore();
	if(m_bKeepForest && pImprovement->GetNewFeature() == FEATURE_FOREST) iScore += 2 * pImprovement->GetExtraScore();
	if(eExistingImprovement != NO_IMPROVEMENT && GC.getImprovementInfo(eExistingImprovement))
	{
		iScore -= GC.getImprovementInfo(eExistingImprovement)->GetExtraScore();
	}

	if (pCity->isCapital()) // this is our capital and needs emphasis
	{
		iScore *= 8;
	}
	else if (pCity->IsOriginalCapital()) // this was a particularly good city and needs a little emphasis
	{
		iScore *= 2;
	}

	return iScore;
}

/// Score the build on the plot, reusing the result of an earlier evaluation as long as
/// nothing that changes the plot yields has happened since. Only the outcome is cached,
/// the m_aiCurrentPlotYields/m_aiProjectedPlotYields buffers stay whatever the last
/// evaluation left in them, exactly like before.
int CvBuilderTaskingAI::GetCachedPlotScore(CvPlot* pPlot, BuildTypes eBuild, ImprovementTypes eImprovement, ImprovementTypes eExistingImprovement, int* piBuildCost)
{
	const unsigned uiStamp = CvPlot::GetYieldStamp();
	if(uiStamp != m_uiPlotScoreStamp)
	{
		m_mPlotScores.clear();
		m_uiPlotScoreStamp = uiStamp;
	}

	// The plot index starts at bit 16; a build index has to fit in the lower 16 bits
	const unsigned long long ullKey = ((unsigned long long)(unsigned)pPlot->GetPlotIndex() << 16) | (unsigned)eBuild;

	std::tr1::unordered_map<unsigned long long, SCachedPlotScore>::const_iterator it = m_mPlotScores.find(ullKey);
	if(it != m_mPlotScores.end())
	{
		if(piBuildCost != NULL)
		{
			*piBuildCost = it->second.iBuildCost;
		}

		return it->second.iScore;
	}

	UpdateProjectedPlotYields(pPlot, eBuild);
	const int iScore = ScorePlot(eImprovement, eExistingImprovement);

	SCachedPlotScore kCached;
	kCached.iScore = iScore;
	kCached.iBuildCost = m_pPlayer->getBuildCost(pPlot, eBuild);
	kCached.uiYieldStamp = uiStamp;
	m_mPlotScores.insert(std::make_pair(ullKey, kCached));

	if(piBuildCost != NULL)
	{
		*piBuildCost = kCached.iBuildCost;
	}

	return iScore;
}

BuildTypes CvBuilderTaskingAI::GetBuildTypeFromImprovement(ImprovementTypes eImprovement)
{
	if(eImprovement == NO_IMPROVEMENT || (int)eImprovement < 0 || (int)eImprovement >= (int)m_aeBuildForImprovement.size())
	{
		return NO_BUILD;
	}

	return m_aeBuildForImprovement[eImprovement];
}

BuildTypes CvBuilderTaskingAI::GetRepairBuild(void)
{
	for(int i = 0; i < GC.getNumBuildInfos(); i++)
	{
		BuildTypes eBuild = (BuildTypes)i;
		CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);

		if(NULL != pkBuild && pkBuild->isRepair())
		{
			return eBuild;
		}
	}

	return NO_BUILD;
}

FeatureTypes CvBuilderTaskingAI::GetFalloutFeature(void)
{
	return static_cast<FeatureTypes>(GC.getNUKE_FEATURE());
}

BuildTypes CvBuilderTaskingAI::GetFalloutRemove(void)
{
	FeatureTypes eFalloutFeature = m_eFalloutFeature;
	if(eFalloutFeature == NO_FEATURE)
	{
		eFalloutFeature = GetFalloutFeature();
	}

	if(eFalloutFeature == NO_FEATURE)
	{
		return NO_BUILD;
	}

	for(int iBuild = 0; iBuild < GC.getNumBuildInfos(); iBuild++)
	{
		BuildTypes eBuild = (BuildTypes)iBuild;
		CvBuildInfo* pBuildInfo = GC.getBuildInfo(eBuild);
		if(NULL != pBuildInfo && pBuildInfo->isFeatureRemove(eFalloutFeature))
		{
			return eBuild;
		}
	}

	return NO_BUILD;
}

/// Central logging repository!
void CvBuilderTaskingAI::LogInfo(CvString strNewLogStr, CvPlayer* pPlayer, bool /*bWriteToOutput*/)
{
	if(!(GC.getLogging() && GC.getAILogging() && GC.GetBuilderAILogging()))
	{
		return;
	}

	// Open the log file
	CvString strFileName = "BuilderTaskingLog.csv";
	FILogFile* pLog;
	pLog = LOGFILEMGR.GetLog(strFileName, FILogFile::kDontTimeStamp);

	CvString strLog, strTemp;

	CvString strPlayerName;
	strPlayerName = pPlayer->getCivilizationShortDescription();
	strLog += strPlayerName;
	strLog += ",";

	strTemp.Format("%d,", GC.getGame().getGameTurn()); // turn
	strLog += strTemp;
	strLog += strNewLogStr;
	pLog->Msg(strLog);
}

void CvBuilderTaskingAI::LogYieldInfo(CvString strNewLogStr, CvPlayer* pPlayer)
{
	if(!(GC.getLogging() && GC.getAILogging() && GC.GetBuilderAILogging()))
	{
		return;
	}

	// Open the log file
	CvString strFileName = "BuilderTaskingYieldLog.csv";
	FILogFile* pLog;
	pLog = LOGFILEMGR.GetLog(strFileName, FILogFile::kDontTimeStamp);

	CvString strLog, strTemp;

	CvString strPlayerName;
	strPlayerName = pPlayer->getCivilizationShortDescription();
	strLog += strPlayerName;
	strLog += ",";

	strTemp.Format("%d,", GC.getGame().getGameTurn()); // turn
	strLog += strTemp;
	strLog += strNewLogStr;
	pLog->Msg(strLog);
}

/// Log flavor information out
void CvBuilderTaskingAI::LogFlavors(FlavorTypes eFlavor)
{
	if(!m_bLogging)
	{
		return;
	}

	// Open the log file
	CvString strLog;
	CvString strTemp;

	// Dump out the setting for each flavor
	if(eFlavor == NO_FLAVOR)
	{
		for(int iI = 0; iI < GC.getNumFlavorTypes(); iI++)
		{
			strLog.clear();
			strTemp.Format("Flavor, %s, %d,", GC.getFlavorTypes((FlavorTypes)iI).GetCString(), m_pPlayer->GetFlavorManager()->GetPersonalityIndividualFlavor((FlavorTypes)iI));
			strLog += strTemp;
			LogInfo(strLog, m_pPlayer);
		}
	}
	else
	{
		strLog.clear();
		strTemp.Format("Flavor, %s, %d,", GC.getFlavorTypes(eFlavor).GetCString(), m_pPlayer->GetFlavorManager()->GetPersonalityIndividualFlavor(eFlavor));
		strLog += strTemp;
		LogInfo(strLog, m_pPlayer);
	}
}

/// Logs all the directives for the unit
void CvBuilderTaskingAI::LogDirectives(CvUnit* pUnit)
{
	if(!m_bLogging)
	{
		return;
	}

	if(m_aDirectives.size() > 0)
	{
		for(int i = 0; i < m_aDirectives.size(); i++)
		{
			LogDirective(m_aDirectives.GetElement(i), pUnit, m_aDirectives.GetWeight(i));
		}
	}
	else
	{
		CvString strLog;
		CvString strTemp;

		strTemp.Format("%d,", pUnit->GetID()); // unit id
		strLog += strTemp;

		strLog += "No directives!";
		LogInfo(strLog, m_pPlayer);
	}
}

void CvBuilderTaskingAI::LogDirective(BuilderDirective directive, CvUnit* pUnit, int iWeight, bool bChosen)
{
	if(!m_bLogging)
	{
		return;
	}

	CvString strLog;
	CvString strTemp;

	strTemp.Format("%d,", pUnit->GetID()); // unit id
	strLog += strTemp;

	strLog += "Evaluating,";

	switch(directive.m_eDirective)
	{
	case BuilderDirective::BUILD_IMPROVEMENT_ON_RESOURCE:
		strLog += "BUILD_IMPROVEMENT_ON_RESOURCE,";
		break;
	case BuilderDirective::BUILD_IMPROVEMENT:
		strLog += "BUILD_IMPROVEMENT,";
		break;
	case BuilderDirective::REPAIR:
		strLog += "REPAIR,";
		break;
	case BuilderDirective::BUILD_ROUTE:
		strLog += "BUILD_ROUTE,";
		break;
	case BuilderDirective::CHOP:
		strLog += "CHOP";
	}

	strLog += GC.getBuildInfo(directive.m_eBuild)->GetType();
	strLog += ",";

	if(directive.m_eResource != NO_RESOURCE)
	{
		CvResourceInfo* pkResourceInfo = GC.getResourceInfo(directive.m_eResource);
		if(pkResourceInfo)
		{
			strLog += pkResourceInfo->GetType();
			strLog += ",";
			CvPlot* pPlot = GC.getMap().plot(directive.m_sX, directive.m_sY);
			strLog += pPlot->getNumResource();
			strLog += ",";
		}
	}
	else
	{
		strLog += ",";
	}

	if(directive.m_eDirective == BuilderDirective::REPAIR)
	{
		CvPlot* pPlot = GC.getMap().plot(directive.m_sX, directive.m_sY);
		if(pPlot->IsImprovementPillaged())
		{
			if(pPlot->getImprovementType() != NO_IMPROVEMENT)
			{
				CvImprovementEntry* pkImprovementInfo = GC.getImprovementInfo(pPlot->getImprovementType());
				if(pkImprovementInfo)
				{
					strLog += pkImprovementInfo->GetType();
				}
			}
		}
		else
		{
			if(pPlot->getRouteType() != NO_ROUTE)
			{
				CvRouteInfo* pkRouteInfo = GC.getRouteInfo(pPlot->getRouteType());
				if(pkRouteInfo)
				{
					strLog += pkRouteInfo->GetType();
				}
			}
		}
	}
	else
	{
		CvPlot* pPlot = GC.getMap().plot(directive.m_sX, directive.m_sY);
		if(pPlot->getImprovementType() != NO_IMPROVEMENT)
		{
			CvImprovementEntry* pkImprovementInfo = GC.getImprovementInfo(pPlot->getImprovementType());
			if(pkImprovementInfo)
			{
				strLog += pkImprovementInfo->GetType();
			}
		}
	}
	strLog += ",";

	strTemp.Format("%d,%d,", directive.m_sX, directive.m_sY);
	strLog += strTemp;

	strTemp.Format("%d,", directive.m_sMoveTurnsAway);
	strLog += strTemp;

	strTemp.Format("%d,", iWeight);
	strLog += strTemp;

	if(bChosen)
	{
		strLog += (", Chosen!");
	}

	LogInfo(strLog, m_pPlayer, GET_PLAYER(pUnit->getOwner()).isHuman());
}

// looks at the current plot to see what it's worth
void CvBuilderTaskingAI::UpdateCurrentPlotYields(CvPlot* pPlot)
{
	m_pTargetPlot = pPlot;
	for(uint ui = 0; ui < NUM_YIELD_TYPES; ui++)
	{
		m_aiCurrentPlotYields[ui] = pPlot->getYield((YieldTypes)ui);

		if(m_bLogging){
			CvString strLog;
			YieldTypes yield = (YieldTypes) ui;
			strLog.Format("Plot Yield Update, %s, %i, %i, %i", FSerialization::toString(yield).c_str(), m_aiCurrentPlotYields[ui], pPlot->getX(), pPlot->getY());
			LogYieldInfo(strLog, m_pPlayer);
		}
	}
}

// looks at the current plot assuming the build to see what it's worth
void CvBuilderTaskingAI::UpdateProjectedPlotYields(CvPlot* pPlot, BuildTypes eBuild)
{
	if(pPlot != m_pTargetPlot)
	{
		UpdateCurrentPlotYields(pPlot);
	}

	CvBuildInfo* pkBuild = GC.getBuildInfo(eBuild);
	if(pkBuild == NULL)
	{
		for(uint ui = 0; ui < NUM_YIELD_TYPES; ui++)
		{
			m_aiProjectedPlotYields[ui] = 0;
		}
		return;
	}

	// Resolve what does not depend on the yield once, the per yield calls below then only
	// recompute the yields themselves.
	const PlayerTypes ePlayer = m_pPlayer->GetID();

	bool bIgnoreFeature = false;
	FeatureTypes eFeature = pPlot->getFeatureType();
	if(eFeature != NO_FEATURE && pkBuild->isFeatureRemove(eFeature))
	{
		bIgnoreFeature = true;
	}

	const ResourceTypes ePlotResource = pPlot->getResourceType();
	const bool bIgnoreResource = (ePlotResource != NO_RESOURCE && pkBuild->isResourceRemove(ePlotResource));

	ImprovementTypes eImprovement = (ImprovementTypes)pkBuild->getImprovement();
	if(eImprovement == NO_IMPROVEMENT)
	{
		if(!pPlot->IsImprovementPillaged() || pkBuild->isRepair())
		{
			eImprovement = pPlot->getImprovementType();
		}
	}

	if(eImprovement != NO_IMPROVEMENT)
	{
#if defined(MOD_IMPROVEMENTS_CREATE_ITEMS)
		ImprovementTypes eNewImprovement = (ImprovementTypes)GC.getImprovementInfo(eImprovement)->GetNewImprovement();
		if(GC.getImprovementInfo(eImprovement)->GetCreateItemMod() <= 2 && eNewImprovement != NO_IMPROVEMENT)
		{
			eImprovement = eNewImprovement;
		}
#endif
	}

	RouteTypes eRoute = (RouteTypes)pkBuild->getRoute();
	if(eRoute == NO_ROUTE)
	{
		if(!pPlot->IsRoutePillaged() || pkBuild->isRepair())
		{
			eRoute = pPlot->getRouteType();
		}
	}

	CvCity* pOwningCity = pPlot->getWorkingCity();

	for(uint ui = 0; ui < NUM_YIELD_TYPES; ui++)
	{
		m_aiProjectedPlotYields[ui] = pPlot->getYieldWithBuild(eBuild, (YieldTypes)ui, false, ePlayer, pOwningCity, bIgnoreFeature, bIgnoreResource, eImprovement, eRoute);
		m_aiProjectedPlotYields[ui] = max(m_aiProjectedPlotYields[ui], 0);

		if(m_bLogging){
			CvString strLog;
			YieldTypes yield = (YieldTypes) ui;
			strLog.Format("Plot Projected Yield Update, %s, %i, %i, %i", FSerialization::toString(yield).c_str(), m_aiProjectedPlotYields[ui], pPlot->getX(), pPlot->getY());
			LogYieldInfo(strLog, m_pPlayer);
		}
	}
}
