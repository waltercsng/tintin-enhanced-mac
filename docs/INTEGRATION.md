# Connect your own scripts

1. Work on a private copy of your startup scripts and exported map. Keep credentials and logs out of Git. Start with a fresh map directory for each game. A file named msdp.map seeds a sibling mapper.sqlite3 on first load. Existing databases take precedence.
2. Compare [the starter](../examples/ui.tin) with your aliases. Keep one owner for mouse configuration, split geometry and drawing. Merge conflicting aliases before loading. The [demo](../examples/demo.tin) shows the data contract. Replace synthetic values with your existing handlers. After your session starts, use paths relative to the client working directory.

```text
#read examples/ui.tin
#map read maps/mygame/msdp.map
uiopen
copymode off
```

3. Update the following values from confirmed game events. Redraw with `#panel refresh` after a batch of changes.

| Panel | Input |
| --- | --- |
| Character | character_info, exp_info and money_info lists |
| Mobs | Replace combat_info, then use `#panel combat` |
| Location | room_info and exit_info lists |
| Party and actions | group_info list and queue_block text |
| Status | _line4 and MSDP_HEALTH, MSDP_MANA, MSDP_MOVEMENT with corresponding _MAX values |
| Chat | Append one sanitized message via `#panel append chat {Hello}` or use `#panel chat` with gmcp[comm][msg]. Avoid duplicate hooks. |

4. Translate room events to gmcp[room][info]. Set num to the confirmed numeric room ID, area or zone to the label, exits keyed by direction and exit_details keyed by direction with to, keyword, door, closed and locked when known. Clear stale fields on room changes. Ensure the room exists in your map before calling `uiroom`. This alias selects the room, reports it to the walker and refreshes. It does not create unknown rooms.
5. Keep travel disabled during setup. The starter leaves _sw_ready unset. The off mode controls mouse and bookmark travel. Explicit movement commands can still send input. Before setting _sw_ready to 1, integrate confirmed room changes, combat state (MSDP_POSITION), blocked moves and door feedback. Avoid duplicate unlock, pick or open handlers. Compare [the NukeFire mapper](../reference/nukefire/mapgmcp.tin) with your server protocol. Start with `swmode safe` on a short known route. Test with a simulated server first.
6. Instant travel can queue unlock, open and direction commands together for known closed or locked doors. A stall can trigger a recalculated retry after five seconds. A second stop ends the run. `swstop` cannot recall sent commands. Check server rules before enabling it.

The manuals cover the full NukeFire adapter. The starter provides only the aliases defined in ui.tin. Files under reference depend on external module loaders, helper aliases and game events. Read them as examples. Loading them wholesale can enable party sharing or write map data.

## Modify and verify

Edit src/panels.c for layout, src/mapper.c for map behavior and src/shared.cpp for shared services. Search src for the specific command before editing. Run `bash build.sh`, `python3 tests/smoke.py` and `bash demo.sh`. Add a regression case for your change. Reinstall with `python3 install.py` when ready. Test new sessions separately.
