# TinTin++ Enhanced · Command reference

NukeFire · [Quick guide](../README.md)

Enter one command at a time. Replace `Scout`, `bank` and the room numbers with your own values. **Esc** or `swstop` cancels pending movement.

## Layout, scrolling and copying

| Command | Action |
| --- | --- |
| `lln` | Redraw the starter layout (reload in the full adapter) |
| `#panel on` / `#panel off` | Show draggable borders / lock sizes and hide borders |
| `#panel layout` / `#panel refresh` | Recalculate layout / update values |
| `#panel max chat` / `#panel restore` | Expand chat / return to normal |
| `#panel end chat` / `#panel end main` / `#panel end combat` | Resume live output in that panel |
| `#panel scroll chat on` / `#panel scroll chat off` | Enable / disable the chat wheel |
| `#panel info` / `#panel info chat` | Inspect all panels / chat only |
| `copymode on` / `copymode off` | Plain text selection / restore mouse controls |
| `#panel reset` | **Overwrite all saved sizes** with defaults |
| `#panel disable` | Leave enhanced panels and **clear panel history** |

Panel names include `character`, `xp`, `money`, `combat`, `room`, `exits`, `chat`, `main`, `map`, `group`, `queue` and `hud`. In iTerm2 use **Option-drag** and **⌘C** to copy while mouse controls remain enabled.

## Map view and search

| Command | Action |
| --- | --- |
| `mapview` | Show zoom, floor, pan and follow settings |
| `mapzoom 100` | Choose 25, 50, 100, 150 or 200 percent |
| `mapcenter` | Return to your character and resume following |
| `mapfollow off` / `mapfollow on` | Hold the explored view / resume automatic return |
| `mfloor up` / `mfloor down` | Inspect one level higher / lower |
| `mfloor 0` / `mfloor auto` | View the starting level / recenter |
| `maptoolbar on` / `maptoolbar off` | Show / hide map buttons |
| `msearch 78617` / `msearch technology` | Find a VNUM / partial room name |
| `msearch note equipment` / `mnote find equipment` | Search notes |

**Mouse** — Wheel zooms, drag pans, hover identifies a room, single-click previews and double-click starts travel when enabled. Click empty space to clear the preview.

## Travel

| Command | Action |
| --- | --- |
| `swstatus` | Check current mode, batch size and walk status |
| `swmode off` | Disable mouse and bookmark travel. Explicit path and map runs remain enabled. |
| `swmode safe` | Wait for room confirmation after each step |
| `swmode turbo` / `swbatch 3` | Use batches / set 1–10 steps per batch |
| `swmode instant` | Default. Send the whole mapped route with unlock and open commands. Retry once after five seconds without progress. |
| `#map run 3001` | Travel to a mapped destination |
| `#path run` | Follow saved steps. Unmapped and mixed paths use confirmed movement. |
| `swstop` / **Esc** | Cancel unsent steps and pending retries. Sent commands cannot be recalled. |

## Party and personal trail

| Command | Action |
| --- | --- |
| `mparty list` / `mparty show Scout` | List group locations / preview Scout without moving |
| `mparty off` / `mparty on` | Stop / resume local position sharing. Auto-enabled by the full NukeFire adapter only. |
| `mtrail` / `mtrail size 50` | Check trail / set 1–500 visits, default 50 |
| `mtrail off` / `mtrail on` / `mtrail clear` | Pause and hide / resume / erase this session’s trail |

## Shared bookmarks, notes and danger flags

| Command | Action |
| --- | --- |
| `mb add bank` / `mb add bank 3010` | Bookmark your current room / a specified VNUM |
| `mb list` / `mb show bank` | List bookmarks / preview a bookmark |
| `mb go bank` | **Start walking** to the bookmark |
| `mb del bank` | Delete the shared bookmark |
| `mnote show` / `mnote show 3010` | Read the current room’s note / another room’s note |
| `mnote add shop` / `mnote edit open late` | Append text / replace the current note |
| `mnote clear` | Delete the current room’s shared note |
| `mdanger add 3010` / `mdanger del 3010` | Flag / unflag a room for everyone. Omit VNUM for here. |
| `mdanger list` | List flagged rooms |
| `mdanger off` / `mdanger on` | Hide / show red markers locally. Avoidance stays active. |

## Shared map database

| Command | Action |
| --- | --- |
| `mapdb status` | Check revision, pending changes and conflicts |
| `mapdb sync` / `mapdb save` | Commit and fetch changes now. Autosave is already active. |
| `mapdb history` / `mapdb conflicts` | Show recent revisions / unresolved records |
| `mapdb review 1` | Inspect conflict 1 |
| `mapdb keep 1` | **Resolve conflict 1** by keeping the current database version |
| `mapdb backup` / `mapdb export` | Create a SQLite snapshot and a standard map export |
