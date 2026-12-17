// DemoPingUnits.j
// Network-safe demo (client-side visuals only): pings all units of a given
// rawcode across the whole map.
//
// Run:
//     script DemoPingUnits 'hfoo'    // ping all Footmen
//     script DemoPingUnits 'hrif'    // ping all Riflemen
//     script DemoPingUnits 'Hpal'    // ping all Paladins
//
// Pings are local visual effects and do not change game state.

globals
    integer DEMO_UNIT_RAWCODE = 0
    group DEMO_UNIT_GROUP = null
endglobals

function DemoPingUnitCallback takes nothing returns nothing
    local unit u = GetEnumUnit()
    if GetUnitTypeId(u) == DEMO_UNIT_RAWCODE then
        call PingMinimapEx(GetUnitX(u), GetUnitY(u), 5.0, 0, 255, 255, true)
    endif
endfunction

function ScriptMain takes integer rawcode returns nothing
    if rawcode == 0 then
        return
    endif
    set DEMO_UNIT_RAWCODE = rawcode
    if DEMO_UNIT_GROUP == null then
        set DEMO_UNIT_GROUP = CreateGroup()
    endif
    call GroupClear(DEMO_UNIT_GROUP)
    call GroupEnumUnitsInRect(DEMO_UNIT_GROUP, GetWorldBounds(), null)
    call ForGroup(DEMO_UNIT_GROUP, function DemoPingUnitCallback)
    call GroupClear(DEMO_UNIT_GROUP)
endfunction
