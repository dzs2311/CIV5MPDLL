-- Optional first lua_probe on the turn-1 checkpoint of river_fort_recovery.
local p=Map.GetPlot(50,15)
assert(Game.GetGameTurn()==1 and p:GetBridgeHitPoints()==0)
local id=p:GetUnit(0):GetID()
p:GetUnit(0):Kill(false,-1)
local u=Players[0]:InitUnit(GameInfoTypes.UNIT_INFANTRY,50,15)
assert(u:GetID()~=id and u:GetPlot()==p)
FortRelieved=true
