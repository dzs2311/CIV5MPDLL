/*	-------------------------------------------------------------------------------------------------------
	© 1991-2012 Take-Two Interactive Software and its subsidiaries.  Developed by Firaxis Games.  
	Sid Meier's Civilization V, Civ, Civilization, 2K Games, Firaxis Games, Take-Two Interactive Software 
	and their respective logos are all trademarks of Take-Two interactive Software, Inc.  
	All other marks and trademarks are the property of their respective owners.  
	All rights reserved. 
	------------------------------------------------------------------------------------------------------- */
#include "CvGameCoreDLLPCH.h"
#include "CvDllCombatInfo.h"
#include "CvDllContext.h"
#include "CvDllCity.h"
#include "CvDllPlot.h"
#include "CvDllUnit.h"

// Read-only siege target for the engine. No city is created, registered or captured.
namespace {
class FortVisualCity final : public ICvCity1
{
	CvPlot& plot;
	PlayerTypes owner;
	unsigned refs;
public:
	FortVisualCity(CvPlot& p, PlayerTypes o) : plot(p), owner(o), refs(1) {}
	static void* operator new(size_t n) { return CvDllGameContext::Allocate(n); }
	static void operator delete(void* p) { CvDllGameContext::Free(p); }
	void* DLLCALL QueryInterface(GUID id) override {
		if (id != ICvUnknown::GetInterfaceId() && id != ICvCity1::GetInterfaceId()) return NULL;
		++refs;
		return this;
	}
	void DLLCALL Destroy() override { if (!--refs) delete this; }
	int DLLCALL GetID() const override { return 0x40000000 + plot.GetPlotIndex(); }
	PlayerTypes DLLCALL GetOwner() const override { return owner; }
	TeamTypes DLLCALL GetTeam() const override { return GET_PLAYER(owner).getTeam(); }
	int DLLCALL GetMaxHitPoints() const override { return plot.bridgeMaxHP(); }
	int DLLCALL GetX() const override { return plot.getX(); }
	int DLLCALL GetY() const override { return plot.getY(); }
	void DLLCALL GetPosition(int& x, int& y) const override { x = GetX(); y = GetY(); }
	ICvPlot1* DLLCALL Plot() const override { return new CvDllPlot(&plot); }
	int DLLCALL GetPopulation() const override { return 1; }
	const char* DLLCALL GetName() const override { return GC.getImprovementInfo(plot.getImprovementType())->GetDescription(); }
	bool DLLCALL CanBuyPlot(int,int,bool) override { return false; }
	CitySizeTypes DLLCALL GetCitySizeType() const override { return CITYSIZE_SMALL; }
	const char* DLLCALL GetCityBombardEffectTag() const override {
		const CvEraInfo* era = GC.getEraInfo(GET_TEAM(GetTeam()).GetCurrentEra());
		return era ? era->GetCityBombardEffectTag() : "";
	}
	bool DLLCALL IsPuppet() const override { return false; }
	int DLLCALL GetStrengthValue(bool) const override { return plot.bridgeDefense() * 100; }
	int DLLCALL FoodDifference(bool) const override { return 0; }
	int DLLCALL GetFoodTurnsLeft() const override { return 0; }
	int DLLCALL GetYieldRate(int) const override { return 0; }
	int DLLCALL GetJONSCulturePerTurn() const override { return 0; }
	IDInfo DLLCALL GetIDInfo() const override { IDInfo id; id.eOwner = owner; id.iID = GetID(); return id; }
	bool DLLCALL IsWorkingPlot(ICvPlot1*) const override { return false; }
	bool DLLCALL CanWork(ICvPlot1*) const override { return false; }
	ICvPlot1* DLLCALL GetCityPlotFromIndex(int i) const override { return i == 0 ? Plot() : NULL; }
	FAutoArchive& DLLCALL GetSyncArchive() override { return plot.getSyncArchive(); }
};
}

CvDllCombatInfo::CvDllCombatInfo(CvCombatInfo* pCombatInfo, PlayerTypes fortOwner)
	: m_fortOwner(fortOwner)
	, m_pCombatInfo(pCombatInfo)
	, m_uiRefCount(1)
{
}
//------------------------------------------------------------------------------
CvDllCombatInfo::~CvDllCombatInfo()
{
}
//------------------------------------------------------------------------------
void* CvDllCombatInfo::QueryInterface(GUID guidInterface)
{
	if(guidInterface == ICvUnknown::GetInterfaceId() ||
	        guidInterface == ICvCombatInfo1::GetInterfaceId())
	{
		IncrementReference();
		return this;
	}

	return NULL;
}
//------------------------------------------------------------------------------
unsigned int CvDllCombatInfo::IncrementReference()
{
	++m_uiRefCount;
	return m_uiRefCount;
}
//------------------------------------------------------------------------------
unsigned int CvDllCombatInfo::DecrementReference()
{
	if(m_uiRefCount == 1)
	{
		delete this;
		return 0;
	}
	else
	{
		--m_uiRefCount;
		return m_uiRefCount;
	}
}
//------------------------------------------------------------------------------
unsigned int CvDllCombatInfo::GetReferenceCount()
{
	return m_uiRefCount;
}
//------------------------------------------------------------------------------
void CvDllCombatInfo::Destroy()
{
	DecrementReference();
}
//------------------------------------------------------------------------------
void CvDllCombatInfo::operator delete(void* p)
{
	CvDllGameContext::Free(p);
}
//------------------------------------------------------------------------------
void* CvDllCombatInfo::operator new(size_t bytes)
{
	return CvDllGameContext::Allocate(bytes);
}
//------------------------------------------------------------------------------
ICvUnit1* CvDllCombatInfo::GetUnit(BattleUnitTypes unitType) const
{
	CvUnit* pkUnit = m_pCombatInfo->getUnit(unitType);
	if(pkUnit)
	{
		return new CvDllUnit(pkUnit);
	}
	else
	{
		return NULL;
	}
}
//------------------------------------------------------------------------------
ICvCity1* CvDllCombatInfo::GetCity(BattleUnitTypes unitType) const
{
	if (m_fortOwner != NO_PLAYER && unitType == BATTLE_UNIT_DEFENDER)
		return new FortVisualCity(*m_pCombatInfo->getPlot(), m_fortOwner);
	CvCity* pkCity = m_pCombatInfo->getCity(unitType);
	return (NULL != pkCity)? new CvDllCity(pkCity) : NULL;
}
//------------------------------------------------------------------------------
ICvPlot1* CvDllCombatInfo::GetPlot() const
{
	CvPlot* pkPlot = m_pCombatInfo->getPlot();
	return (NULL != pkPlot)? new CvDllPlot(pkPlot) : NULL;
}
//------------------------------------------------------------------------------
bool CvDllCombatInfo::GetAttackerAdvances() const
{
	return m_pCombatInfo->getAttackerAdvances();
}
//------------------------------------------------------------------------------
bool CvDllCombatInfo::GetVisualizeCombat() const
{
	return m_pCombatInfo->getVisualizeCombat();
}
//------------------------------------------------------------------------------
int CvDllCombatInfo::GetDamageInflicted(BattleUnitTypes unitType) const
{
	return m_pCombatInfo->getDamageInflicted(unitType);
}
//------------------------------------------------------------------------------
int CvDllCombatInfo::GetFinalDamage(BattleUnitTypes unitType) const
{
	return m_pCombatInfo->getFinalDamage(unitType);
}
//------------------------------------------------------------------------------
void* CvDllCombatInfo::TEMPGetRawCombatInfo() const
{
	return m_pCombatInfo;
}
//------------------------------------------------------------------------------
const CvCombatMemberEntry* CvDllCombatInfo::GetDamageMember(int iIndex) const
{
	if(iIndex < m_pCombatInfo->getMaxDamageMemberCount())
		return &m_pCombatInfo->getDamageMembers()[iIndex];
	return NULL;
}
//------------------------------------------------------------------------------
int CvDllCombatInfo::GetDamageMemberCount() const
{
	return m_pCombatInfo->getDamageMemberCount();
}
//------------------------------------------------------------------------------
int CvDllCombatInfo::GetMaxDamageMemberCount() const
{
	return m_pCombatInfo->getMaxDamageMemberCount();
}
//------------------------------------------------------------------------------
bool CvDllCombatInfo::GetDefenderRetaliates() const
{
	return m_pCombatInfo->getDefenderRetaliates();
}
//------------------------------------------------------------------------------
int	CvDllCombatInfo::GetNuclearDamageLevel() const
{
	return m_pCombatInfo->getAttackNuclearLevel();
}
//------------------------------------------------------------------------------
bool CvDllCombatInfo::GetAttackIsRanged() const
{
	return m_pCombatInfo->getAttackIsRanged();
}
//------------------------------------------------------------------------------
bool CvDllCombatInfo::GetAttackIsBombingMission() const
{
	return m_pCombatInfo->getAttackIsBombingMission();
}
//------------------------------------------------------------------------------
bool CvDllCombatInfo::GetAttackIsAirSweep() const
{
	return m_pCombatInfo->getAttackIsAirSweep();
}
//------------------------------------------------------------------------------
bool CvDllCombatInfo::GetDefenderCaptured() const
{
	return m_pCombatInfo->getDefenderCaptured();
}
