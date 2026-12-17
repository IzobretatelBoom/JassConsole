// FindItemJass.j
//
// Real JASS script. Pings every item with the rawcode passed from the console.
//
// Run:
//     script FindItemJass 'I000'
//
// The rawcode can also be passed as a number, e.g. 0x49303030.

globals
    integer FIND_RAWCODE = 0
endglobals

function PingItem takes nothing returns nothing
    local item it = GetEnumItem()
    if GetItemTypeId(it) == FIND_RAWCODE then
        call PingMinimapEx(GetItemX(it), GetItemY(it), 10.0, 255, 0, 0, true)
    endif
endfunction

function ScriptMain takes integer rawcode returns nothing
    set FIND_RAWCODE = rawcode
    call EnumItemsInRect(GetWorldBounds(), null, function PingItem)
endfunction
