// DemoPingItems.j
// Network-safe demo (client-side visuals only): pings all items on the map,
// or only items of the given rawcode.
//
// Run:
//     script DemoPingItems 'I000'    // only items with rawcode 'I000'
//     script DemoPingItems 0         // all items
//
// Pings are local visual effects and do not change game state.

globals
    integer DEMO_ITEM_RAWCODE = 0
endglobals

function DemoPingItemCallback takes nothing returns nothing
    local item it = GetEnumItem()
    if DEMO_ITEM_RAWCODE == 0 or GetItemTypeId(it) == DEMO_ITEM_RAWCODE then
        call PingMinimapEx(GetItemX(it), GetItemY(it), 5.0, 255, 200, 0, true)
    endif
endfunction

function ScriptMain takes integer rawcode returns nothing
    set DEMO_ITEM_RAWCODE = rawcode
    call EnumItemsInRect(GetWorldBounds(), null, function DemoPingItemCallback)
endfunction
