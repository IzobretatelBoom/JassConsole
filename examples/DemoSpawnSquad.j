// DemoSpawnSquad.j
// Single-player demo (real JASS via UjAPI): spawns a squad around the camera
// target for the local player and selects all spawned units.
//
// Run:
//     script DemoSpawnSquad 'hfoo' 5
//     script DemoSpawnSquad 'hrif' 3
//
// Arguments:
//     rawcode - unit type id ('hfoo' = Footman, 'hrif' = Rifleman, ...).
//               0 or empty -> 'hfoo'
//     count   - how many units to spawn (clamped to 1..12)
//
// WARNING: single-player only. Creating units locally in multiplayer will
// desync the game.

globals
    integer DEMO_SQUAD_TYPE = 0
    integer DEMO_SQUAD_COUNT = 1
endglobals

function ScriptMain takes integer rawcode, integer count returns nothing
    local player p = GetLocalPlayer()
    local real cx = GetCameraTargetPositionX()
    local real cy = GetCameraTargetPositionY()
    local real angle
    local real radius
    local real x
    local real y
    local unit u
    local integer i

    if rawcode == 0 then
        set DEMO_SQUAD_TYPE = 'hfoo'
    else
        set DEMO_SQUAD_TYPE = rawcode
    endif
    if count < 1 then
        set count = 1
    endif
    if count > 12 then
        set count = 12
    endif
    set DEMO_SQUAD_COUNT = count

    call ClearSelection()
    set i = 0
    loop
        exitwhen i >= DEMO_SQUAD_COUNT
        set angle = (6.2831853 / DEMO_SQUAD_COUNT) * i
        if DEMO_SQUAD_COUNT > 1 then
            set radius = 220.0
        else
            set radius = 0.0
        endif
        set x = cx + Cos(angle) * radius
        set y = cy + Sin(angle) * radius
        set u = CreateUnit(p, DEMO_SQUAD_TYPE, x, y, 270.0)
        call SelectUnit(u, true)
        set u = null
        set i = i + 1
    endloop
    call PingMinimap(cx, cy, 3.0)
endfunction
