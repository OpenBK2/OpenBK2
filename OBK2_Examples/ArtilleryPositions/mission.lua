-- Call after units spawn. Omit unitClass for both kinds, or pass
-- CLASS_FIELD_ARTILLERY or CLASS_ASSAULT_SPG to select just one.
function GetArtilleryPositions( playerIndex, unitClass )
	local positions = { n = 0 };
	if playerIndex == nil or playerIndex < 0 or IsPlayerPresent( playerIndex ) == 0 then
		return positions;
	end;

	-- GetUnitRPGStats returns -1 for the model ID. Within CLASS_ASSAULT_SPG,
	-- these stock MechUnitRPGStats weights distinguish the dedicated SPGs.
	-- Check this list again if a mod changes weights or adds assault guns.
	local spgByWeight = {
		[11000] = "Wespe",
		[15200] = "Ho-Ro",
		[18000] = "Bishop",
		[23000] = "M7 Priest", -- US and British variants
		[24400] = "Hummel",
		[25900] = "Sexton",
		[27000] = "M12",
		[37000] = "M40"
	};

	local units = GetUnitListOfPlayerArray( playerIndex );
	for i = 1, units.n do
		local id = units[i];
		if IsAlive( id ) > 0 then
			local kind, model, class, price, hp, weight = GetUnitRPGStats( id );
			-- Squad classes share numbers with mechanical unit classes.
			if kind == TYPE_MECH and ( unitClass == nil or class == unitClass ) then
				local name = nil;
				if class == CLASS_FIELD_ARTILLERY then
					name = "Field artillery";
				elseif class == CLASS_ASSAULT_SPG then
					name = spgByWeight[weight];
				end;
				if name ~= nil then
					local x, y = ObjectGetCoord( id );
					-- The engine returns (-1, -1) for an unavailable position.
					if x ~= -1 or y ~= -1 then
						positions.n = positions.n + 1;
						positions[positions.n] = { id = id, class = class, name = name, x = x, y = y };
					end;
				end;
			end;
		end;
	end;
	return positions;
end;

-- Example for player index 1. Call again to refresh moving units.
-- local guns = GetArtilleryPositions( 1 );
-- for i = 1, guns.n do
--     local gun = guns[i];
--     Trace( gun.name .. " #" .. gun.id .. " at (" .. gun.x .. ", " .. gun.y .. ")" );
-- end;
