# TinTin++ UI enhancements

User manual for the optimized Mac client and the NukeFire `full_nuke` layout

**For everyday play**, keep `#panel off` and `copymode off` after setting up your panels. The first hides the borders and locks your sizes. The second keeps the mouse wheel working. In iTerm2, hold **⌥ Option** while dragging to select text.

[First setup](#first-setup) · [Screen guide](#screen-guide) · [Resize and save](#resize-and-save) · [Scroll](#scroll) · [Copy text](#copy-text) · [Commands](#commands) · [Troubleshooting](#troubleshooting)

See the [shared mapper and route preview guide](TINTIN-MAPPER.md) for hover, click preview, backups and conflicts.

## First setup

Enter commands one at a time at the TinTin++ input line.

1. The demo runs `uiopen` automatically. In a connected starter session, run it after loading your map.
2. Type `#panel on`. Divider lines appear. Drag the line below chat to give messages more or less room.
3. Release the mouse button to save. Type `#panel off` to hide the dividers and use their space for content.
4. Move the pointer over chat and scroll up. Type `#panel end chat` to return to the latest message.

If you already saved a layout, a new client loads those sizes when you enter `full_nuke`. You can skip steps 2 and 3 unless you want to resize.

## Screen guide

The diagram shows the normal arrangement. The lines mark panel boundaries.

```text
┌─────────────────┬───────────────────────────────┬───────────────────┐
│ Character       │ Chat                          │ Map               │
│ XP and credits  ├───────────────────────────────┤                   │
│ Mobs / combat   │ Game output                   ├───────────────────┤
│ Room            │                               │ Connected players │
│ Exits           │                               ├───────────────────┤
│                 │                               │ Action queues     │
├─────────────────┴───────────────────────────────┴───────────────────┤
│                  Health     Mana     Movement                       │
│ Game prompt                                                         │
│ Command input                                                       │
└─────────────────────────────────────────────────────────────────────┘
```

| Area | Names to use in commands | What to expect |
| --- | --- | --- |
| Top center | `chat` | Colored messages on a grey background, with independent scrollback |
| Center | `main` | Game output and the main TinTin++ scrollback buffer |
| Upper left | `character`, `xp`, `money` | Character details, progress and credits |
| Middle left | `combat` | Dark, top-aligned mobs panel. Target and health update automatically during combat when the game supplies them |
| Lower left | `room`, `exits` | Location and available directions |
| Right | `map`, `group`, `queue` | Map, connected characters and queued actions |
| Bottom | `hud` | Centered one-line status above separate prompt and input rows |

**Window size** — At 115 columns or more, the status line shows full bars. At 72–114 columns it switches automatically to compact HP, mana and movement values. Below 72 columns or 19 rows, the normal multi-panel layout gives way to the game view. Enlarge the window or reduce the terminal font size to bring the panels back.

## Resize and save

Type `#panel on` and drag a divider without holding a modifier key.

- Drag either vertical divider to change the width of a side column.
- Drag below chat to change its height. Drag between side panels to redistribute their space.
- The status line stays one row high. The divider above it is fixed.
- Double-click a movable divider to reset that dimension. Use `#panel reset` only if you want to replace **all saved sizes** with defaults.

Release the button to save automatically, then type `#panel off`. Scrolling remains available and the hidden borders leave room for more content.

Sizes are stored in `~/.tintin/panels-v1` and shared by sessions in the same client. Separate running clients do not synchronize changes live. Each session keeps its own scroll positions and history.

## Scroll

Move the pointer over the panel you want to read. Each wheel event moves three rows.

- **Chat and combat** — Scroll up for older messages or combat updates. While you read, a count indicates new content. Scroll down to the latest entry or type `#panel end chat` or `#panel end combat`.
- **Game output** — Scroll up to review the transcript. Use `#panel end main` to resume live output.
- **Information panels** — Scroll down to reveal content that extends below the visible area. For example, `#panel end group` returns to the top of the group list.
- **Map** — Scroll to zoom and drag to pan. See [door indicators and automatic unlocking](TINTIN-MAPPER.md#door-indicators) for the ◇ open, ■ closed, ✕ locked and ? unknown symbols.

Chat retains up to 5,000 messages and combat retains up to 10,000 lines. These histories live in memory. Closing the client or running `#panel disable` clears panel history.

## Copy text

### iTerm2

Keep mouse reporting enabled in the iTerm2 profile. If you previously enabled copy mode, type `copymode off` once.

1. Scroll over chat to find the message.
2. Hold **⌥ Option** and drag across the text. Release the mouse button, then release Option.
3. Press **⌘C** to copy. Scroll normally to keep reading.

[How iTerm2 handles selection during mouse reporting](https://iterm2.com/help/)

### Ghostty

With `copymode off`, hold **Shift** while dragging, then press **⌘C**. Release Shift before scrolling. If the selection shortcut is unavailable, check [Ghostty’s mouse-shift-capture setting](https://ghostty.org/docs/config/reference#mouse-shift-capture).

### Plain drag selection

Type `copymode on` to select with a normal drag. This temporarily turns off mouse reporting across the client, so panel scrolling and resizing pause. Type `copymode off` to restore them. You can leave the panel borders hidden throughout.

## Commands

| Goal | Command | Result |
| --- | --- | --- |
| Reload layout scripts | `lln` | Redraws in the starter. Reopens the layout in the full adapter |
| Redraw the current layout | `#panel layout` | Recalculates panel positions and repaints the screen |
| Refresh displayed values | `#panel refresh` | Updates panel content |
| Edit sizes | `#panel on` | Shows draggable borders |
| Lock sizes | `#panel off` | Hides borders and keeps history |
| Expand chat | `#panel max chat` | Temporarily enlarges chat. Repeat to toggle back |
| Leave any expanded view | `#panel restore` | Returns to the current saved arrangement |
| Toggle one panel’s wheel | `#panel scroll chat off` or `#panel scroll chat on` | Changes only chat wheel handling |
| Inspect a panel | `#panel info chat` | Shows geometry, history, scroll state and mouse settings |
| Inspect every panel | `#panel info` | Lists all panels in the session |
| Reset all sizes | `#panel reset` | Saves the default dimensions over your custom sizes |
| Leave enhanced panels | `#panel disable` | Returns to the original layout and clears panel history. Saved sizes remain |

Substitute a name from the screen guide for `chat` in panel-specific commands. For example, use `#panel max group` to review a long list of connected players.

## Troubleshooting

| Symptom | What to do |
| --- | --- |
| Chat will not scroll | Release modifier keys. Type `copymode off`, then `#panel scroll chat on`. Place the pointer over chat and scroll up when there are older messages. |
| Wheel recalls previous commands | Enable terminal mouse reporting and check for wheel-to-arrow key mappings. |
| Cannot select text | Use Option-drag in iTerm2 or Shift-drag in Ghostty. For plain dragging, use `copymode on` and restore `copymode off` afterward. |
| Panels disappeared | Enlarge the window, type `#panel restore`, then `#panel layout`. If panels are disabled, use `lln` followed by `#panel on`. |
| Chat looks frozen or shows a new-message count | Type `#panel end chat` to resume live chat. |
| Borders disappeared | Type `#panel on` to edit again. Your saved sizes remain in place. |
| Layout looks stale after resizing | Try `#panel layout` first. In the starter, reread ui.tin and run `uiopen` to apply script changes. Neither command requires another login. |
| New native features are missing | A running process keeps its original executable. Start the updated optimized client when convenient. A layout reload cannot install native changes into a running session. |

**Reading diagnostics** — In `#panel info chat`, `wheel=1` means chat accepts wheel events if terminal mouse reporting is active. `editing=0` means borders are locked. `offset=0` means chat is live, and `new` counts unread updates. The main buffer uses `offset=-1` for live output.
