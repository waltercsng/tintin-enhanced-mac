# TinTin++ shared mapper and route preview

Run `bash demo.sh` for an offline map. Try hover and zoom. The following guide describes the full NukeFire integration. Travel requires live room events. Paths are examples.

1. Enter `mapdb status`. Look for a revision, conflict count and zero pending edits. The native equivalent is `#map db status`.
2. In the map's two bottom rows, **Here** shows your current VNUM and name. Move over the room symbol to see its VNUM, name and note. Long text ends with an ellipsis. The pointer needs to be over the room itself, away from the horizontal connector.
3. Click a room once. Cyan marks the route, yellow marks the target and white indicates hover. **Target** shows the VNUM, step count and name. Move off the room to see the selected target again. Click empty map space to clear.
4. Check a second character in another updated client. Both see committed map discoveries. Position, hover, preview and the active TinTin++ path stay independent.

## Party tracking

Party tracking starts automatically for every character when the NukeFire mapper loads the shared map. Use `mparty off` to disable it for the current map session. Characters can share a process or use separate processes on the same Mac with the same map directory.

| Command | Result |
| --- | --- |
| `mparty on` | Enable local sharing and show group positions. |
| `mparty list` | List group members and their room VNUMs. |
| `mparty show Scout` | Preview Scout’s last known room without moving or following. |
| `mapcenter` | Return to your character. |
| `mparty off` | Stop sharing and remove the party overlay for this session. |

Look for **pink rooms** and a **P** at alternate zoom levels. Hover to see the names in that room. The Here line lists group members beside you. Danger and route highlighting take priority over pink. If names are clipped, use `mparty list`.

Your game’s group data identifies nearby members. Remote locations require another participating local client with a confirmed room. Missing locations appear as `[unknown]`. The display checks for changes about every 0.4 seconds. After an unexpected disconnect a marker can remain for about 12 seconds.

Sharing writes character names, VNUMs and timestamps to a local file named `mapper-party.sqlite3` beside the map database. Anyone with access to that file can read those records. Tracking ignores expired positions and cleans them up during active updates. They are excluded from room history and map backups. No tracking commands are sent to the game.

## Explore the map

**Vertical exits** appear as ↑ for up, ↓ for down and ↕ for both in the Here row and when hovering. At 100% zoom look along the left edge of each room for separate arrows. At 25% and 50%, a single arrow symbol takes the room marker’s place and reverse video identifies your current room. At 150% and 200%, look for `^` and `v` beside the marker. For example, `^@v` means you can go both up and down from your current room.

Move the pointer over the map and turn the wheel to zoom. **Left-drag** to move the map in room-sized increments. Dragging does not issue movement commands. Dragging a visible panel divider still resizes the panel. If you only want to explore, enter `swmode off` to disable double-click walking.

The toolbar appears above the two information rows. Narrow panels use the same buttons without brackets. At the four-row minimum the toolbar hides automatically.

| Button | Command | Action |
| --- | --- | --- |
| `−` and `+` | `mapzoom 100` | Step through 25, 50, 100, 150 and 200 percent. The command takes a number without the percent sign. |
| `H` | `mapcenter` | Return to the character and resume following. Double-clicking the current room does the same. |
| `^` and `v` | `mfloor up`, `mfloor down` | Inspect the level above or below the current view. `mfloor 0` selects the anchor level. `mfloor auto` recenters. |
| `*` | | Pin the selected room for this session. Click empty space and then `*` to view it. Selecting another room and pressing `*` replaces the pin. |
| `X` | `swstop` | Stop pending speedwalk steps. |
| | `maptoolbar off` or `maptoolbar on` | Hide or show controls for this session. |
| | `mapview` | Show zoom, relative floor, pan offsets, toolbar and follow state. |

Panning, viewing a pin or changing floors holds the map at an exploration point. **After 10 seconds without map interaction** it recenters on your current position, keeping the zoom. Use `mapfollow off` to hold the view indefinitely and `mapfollow on` to return. The **Here** row always identifies the character's actual location.

The 100% view retains the block graphics. Smaller scales use compact symbols. Larger scales enlarge room targets. At these alternate scales `@` marks your character. At 200% the interior shows a five-digit room number where space permits. Hover for the full VNUM and room name. Floors are relative to mapped up and down links, so an empty level can indicate missing connections. No view control changes your map database or character position.

## Door indicators

Look for door symbols on the map and beside the directions in **Here**. Hover over another room for its known doors. For example, `Here [3001] N:■ E:✕ U:◇` means north is closed, east is locked and the upward door is open.

| Symbol | Map color | Last observation |
| --- | --- | --- |
| ◇ | Green | Open door |
| ■ | Yellow | Closed, lock unconfirmed or unlocked |
| ✕ | Red | Locked |
| ? | Grey | Known door, state unknown |

An unmarked passage has no known door. At 100%, 150% and 200% zoom, read the symbols on the room edges. At 50%, east and west have separate marks. At 25%, a room has just one cell. Compact views prioritize existing player, vertical, route, danger and party markers. Hover for direction details when symbols compete for space.

Door observations are shared through `mapper.sqlite3` across characters using the same map. Both sides update together when the map confirms a reciprocal connection. Temporary instances are excluded. The last observation stays until new information replaces it, even across restarts. Another player can change a door before you see an update. A closed report alone cannot establish whether a door is locked.

**Try a door in safe mode**

1. Type `swmode safe` and single-click a room across a familiar door. Check the destination.
2. Double-click to walk. At a known closed door the client tries to open it. If locked, it attempts a directional unlock using the game's available keys, then reopens the door. It waits for confirmation before moving. It never issues a pick command for this sequence.
3. Use `swstop` or **Esc** to cancel. A missing key, repeated obstruction, conflicting destination or missing door confirmation stops the attempt. If the door needs a special keyword or puzzle, handle it manually and preview the route again.

## Instant travel and recovery

**Instant is the default for fully mapped directional routes.** It applies to `#path run`, `#map run`, `goto`, double-click movement and bookmark travel. Before sending, the runner checks the route and inserts an unlock and an open command before every known closed or locked door. For example, two moves east with a closed gate at the second exit send `e`, `unlock gate east`, `open gate east`, `e` immediately in that order. A stored door keyword takes priority over the generic word `door`.

**Commands already sent cannot be recalled.** If a door stays shut, later directions can move you away from the intended route. The server controls actual execution speed. Use `swmode safe` to wait for each move when you need more control.

1. The client tracks your original destination and the last confirmed room. A change of room restarts the five-second timer. Repeated reports of the same room do not.
2. After five seconds without movement, the client recalculates from the last confirmed room. It avoids the failed connection when another safe route is available. If necessary, it tries the same connection once more.
3. A second five-second stall ends the run. An unavailable route, manual stop, combat, session change or conflicting movement controller also stops recovery. Use `swstop`, **Esc** or `#path stop` to cancel a pending retry.

If the route includes an unmapped movement or a custom command, the saved path uses confirmed steps. Custom actions run once in order. The client does not replay them automatically. An unresolved door or a failed step stops this fallback. The directional runner ignores explicit delay arguments and saved step delays. Confirmation waits still apply in the fallback.

## Travel with `#map run`

Use `#map run 3001` or `#map run {Room Name}` with a mapped destination. Older forms such as `#map run 3001 0.5` still work. The delay is ignored. No visible map panel is required.

The route uses ordinary directions and skips blocked, dangerous or disputed connections. Special exits may require manual travel. The client saves the route in `#path` and updates its position as rooms are confirmed. A retry replaces the remaining route. The `END OF RUN` event fires on confirmed arrival.

## Travel with `#path run`

| Command | Effect |
| --- | --- |
| `#path run` | Follow the remaining saved steps |
| `#path run 0.5` | Same directional run, with the legacy delay ignored |
| `#path stop` | Cancel pending movement or recovery |
| `#path get` | Inspect path length and position |
| `swstatus` | Check the current mode and run status |

For example, `#path unzip 2e` replaces your path with two eastward moves. Enter `#path run` to start. Check your location and saved position before restarting a cancelled run. Keep each direction in a separate entry. Paths made entirely of custom commands use the original TinTin++ command runner.

## Double-click speedwalk

**A double-click now sends movement commands.** Use `swmode off` for preview-only operation. To test walking, use `swmode safe` in a familiar area, single-click a nearby room to check the route, then double-click the same room within 450 ms. A drag cancels click recognition. The lower row shows the destination VNUM and confirmed steps. Only the active character travels.

| Command | Behavior |
| --- | --- |
| `swstatus` | Show whether a walk is active, the mode and the Turbo batch size |
| `swmode safe` | Send one direction, then wait for the matching room report |
| `swmode turbo` | Send mouse walks in batches with confirmation between batches |
| `swbatch 3` | Set the Turbo batch size for this session, from 1 to 10 |
| `swmode instant` | Default. Send mapped directions and door commands immediately |
| `swmode off` | Keep hover and preview, disable double-click movement |
| `swstop` or **Esc** | Cancel moves still pending in the client |

Stop an active walk before changing settings. **Already sent commands cannot be recalled.** In Instant mode this may include the whole route. Turbo can have several commands in flight. Safe mode gives you the most control.

The preview uses weighted exits and skips blocked, avoided and disputed links. Walking requires a standing character, matching game and mapper locations and an unambiguous route of ordinary compass or vertical directions. It can open and unlock doors on the route. It skips custom map commands and implicit global shortcuts. A blocked destination is refused. A preview of a special exit may be visible even when the controller cannot walk it.

In confirmed mode the client stops for combat, an unexpected room, a session switch, lost confirmation for eight seconds or a conflicting movement controller. If one outstanding step is explicitly rejected, the controller excludes that connection and tries one alternate route. It stops when a batch failure makes the position uncertain. This exclusion does not edit the map.

A stationary Map Hunt, including Bothunt's hunting stage, can pause and resume after confirmed arrival. A stopped or failed walk leaves the hunt paused. Check your location before manually resuming. Travel, recovery, timed paths and automation without a safe pause point can prevent starting a walk. The current TinTin++ path is kept separate.

Use Option-drag in iTerm2 or Shift-drag in Ghostty for selection. Hover needs terminal mouse reporting. `copymode on` suspends mouse interaction. Leave the map pane to clear hover. If the map is cramped, drag the divider below it in `#panel on`.

## Search, bookmarks and notes

| Command | Result |
| --- | --- |
| `msearch 3010` | Preview a VNUM without moving. |
| `msearch technology` | Find partial room names, ignoring case. |
| `msearch note equipment` or `mnote find equipment` | Search saved notes. |
| `mb add bank 3010` | Bookmark a room. Omit the number for your current room. |
| `mb list`, `mb show bank` | List names and VNUMs or preview one bookmark. |
| `mb go bank` | Start a speedwalk using your current mode. Use `swstop` to cancel. |
| `mb del bank` | Remove the shared bookmark. |
| `mnote add equipment shop` | Append to the current room’s note. |
| `mnote edit open late` | Replace the entire current note. |
| `mnote show 3010` | Read a note. Omit the number for your current room. |
| `mnote clear` | Clear the current room’s note for everyone. |

Search shows up to ten results and the step count along the weighted route. A single match previews automatically. For multiple matches, use `msearch VNUM` to select one. Use `mapcenter` to return. Bookmark names accept 1–32 letters, digits, hyphens or underscores. Names ignore case. Delete an existing name before reusing it. Notes accept up to 512 bytes of plain text without braces.

## Danger flags and breadcrumbs

Use `mdanger add 3010` to mark a dangerous room red. Omit the number to mark your current room. Check flags with `mdanger list` and remove one with `mdanger del 3010`. **This affects all Phase 5 clients sharing the database.** Automatic routes avoid flagged rooms and reject flagged destinations. Manual movement is still possible. Commands already sent to the game cannot be recalled. Use `mdanger off` to hide red highlights locally and `mdanger on` to restore them. Both settings keep avoidance enabled.

Bookmarks appear in gold. Purple breadcrumbs fade with visit order. Each session tracks its last 50 confirmed room visits by default. Use `mtrail` to check the count, `mtrail size 100` to change the limit (1–500), `mtrail off` to pause and hide, `mtrail on` to resume, or `mtrail clear` to forget the trail. Previewing and hovering leave no trail.

Bookmarks and danger flags are saved immediately in the shared SQLite database. Legacy map exports omit these markers. Room notes use existing room deltas. Breadcrumbs stay in memory. Older clients ignore the markers until restarted.

## What gets saved

The first updated client to read `db/nukefire/msdp.map` seeds `mapper.sqlite3` beside it. Later clients load the database. Keep the legacy file for older clients. Other map filenames retain the legacy workflow.

Changes to rooms, notes, exits, weights and flags are committed as a transaction after the current input or game update. This combines related edits from one update. Other active clients check for changes about every 150 ms. Busy databases retry. The legacy 30-second autosave switch no longer controls these commits. `ms` and `mapsave` flush to SQLite. The initial map header, legends and terrain definitions are retained for exports. Per-session display settings do not sync.

The script treats GMCP room field `temporary` equal to 1 or true as local. For known temporary zones, set a session variable such as `#var mapTemporaryZones[42] 1` **before entering**. Without a signal or a configured zone the mapper treats discoveries as permanent. Remove an entry with `#unvar mapTemporaryZones[42]`. Manual overlay commands are `mapdb temporary` and `mapdb permanent`. Returning to permanent mode discards overlay changes. Use these only when needed.

| Command | Purpose |
| --- | --- |
| `mapdb status` | Flush changes and show revision, open conflicts and pending count |
| `mapdb sync` or `mapdb save` | Commit and fetch changes immediately |
| `mapdb history` | Show the ten latest revisions, room numbers and session names |
| `mapdb conflicts` | Show up to ten recent unresolved records |
| `mapdb review 1` | Inspect proposed and previously committed room records for conflict 1 |
| `mapdb keep 1` | Keep the current database version and archive conflict 1 |
| `mapdb backup` or `mapdb export` | Create a timestamped SQLite snapshot and standard TinTin++ map |

Independent field edits merge. On incompatible edits the committed field stays in place and the competing version goes to review. Check the room's current values before resolving. To use a proposed note, edit that room with the normal mapper commands, verify the result and then archive the conflict. If a stale session tries to revive a deleted room, the deletion wins pending review.

## Backups and migration

Daily snapshots and exports go under `db/nukefire/map-backups/` while the updated client is running. The client checks every five minutes, retains daily files for 30 days and leaves manually timestamped exports alone. Do not copy an open SQLite file by itself. Its latest records can still be in the WAL. Use `mapdb backup`.

**Older processes cannot participate in SQLite synchronization.** If they continue saving after the first import, their later changes remain in the legacy file. They can still overwrite one another. Preserve independent exports from each old character before closing it, using distinct new filenames with `#map write`. Unsaved edits already lost from an old process cannot be reconstructed from a newer file.
