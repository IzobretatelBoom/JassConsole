// GlobalBridge.j
// Read a map integer global, add delta, write it back (via UjAPI).
// Usage:
//     script GlobalBridge udg_Gold 100
function ScriptMain takes string globalName, integer delta returns nothing
    local jassthread t = GetJassMainThread()
    local integer value = GetJassGlobalInteger(t, globalName)
    call SetJassGlobalInteger(t, globalName, value + delta)
endfunction
