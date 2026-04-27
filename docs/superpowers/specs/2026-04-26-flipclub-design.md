# flipClub — Design Spec

**Date:** 2026-04-26
**Status:** Approved (verbal), pending written review
**Target:** Flipper Zero (stock + Momentum firmware)
**Toolchain:** `ufbt`, pure C, `.fap` package

## 1. One-line concept

Your Flipper's dolphin is your fighter. Hack more → stronger pet. Two Flippers meet in person → tap to pair → battle over Sub-GHz → winner's dolphin gets real XP.

## 2. Why this exists

Inspired by the original Digimon V-Pet keychain ritual: meet another kid, dock devices, watch your monsters fight. Inspired by walking out of BSides Charm and seeing a Flipper Zero on every other belt. The combination: a multiplayer battle ritual, but built around the fact that Flippers **already track XP and mood** based on real hacking activity. The pet is your hacker reputation, made tangible and competitive.

This is **not** a Tamagotchi. There is no separate creature to feed, clean, or keep alive. The Flipper stays a dev tool; flipClub just visualizes its existing dolphin as a battleable avatar.

## 3. Core loop

1. Open flipClub → see your **Pet Card**: dolphin sprite scaled by `level`, mood face from `butthurt`, animated stat block.
2. **Tap to pair** with another Flipper (NFC handshake exchanges a 4-byte session ID + agreed Sub-GHz frequency).
3. **Sub-GHz battle** runs (~15 sec): 3 attack exchanges + 4th-round decider. Resolution is deterministic from both sides' stat vectors + a combined RNG seed (XOR of both nonces — neither side can rig the dice). Each round opens a ~700ms input window for one of {mash A to attack, hold left to dodge, hold right to taunt} — modifies the round outcome but doesn't trump stats.
4. Winner: `dolphin_deed(DolphinDeedPluginGameWin)` (+10 real dolphin XP, capped by daily limit). Loser: no real penalty, just app-internal W/L record updates.
5. **Async mode:** NFC pet-card "trade" stores opponent's snapshot in your collection — like baseball cards, no battle.

## 4. Pet stats

Pulled live from `RECORD_DOLPHIN` at battle time, blended with app-internal counters.

| Pet stat | Source | Notes |
|---|---|---|
| **Level / form** | `dolphin_stats().level` | Sprite tree branches at lvl 1/2/3 (stock) and 5/10/20/30 (Momentum) |
| **HP** | `100 + icounter / 20` | More XP, more HP. Capped to fit packet. |
| **Attack** | derived from XP brackets (logarithmic) | Lvl 30 is not 30× lvl 1 |
| **Mood modifier** | `butthurt` band | Happy (0–4) = +attack; OK (5–9) = neutral; Angry (10–14) = +defense, +crit |
| **Class** | App-internal, one-time pick | Sniffer (sub-GHz weighted), Tagger (NFC weighted), Payload (BadUSB weighted), Generalist. Affects move pool & sprite art. |
| **W/L** | App save file | `/ext/apps_data/flipclub/stats.bin`, versioned + CRC |

Class choice on first run. Flavor + minor mechanical bias, not a hard gate.

## 5. Architecture

```
flipclub/
├── application.fam              # appid=flipclub, requires=[gui], category=Games
├── flipclub.c                   # entry_point, ViewDispatcher + SceneManager setup
├── scenes/
│   ├── scene_main_menu.c        # Battle / Trade / Pet Card / Settings
│   ├── scene_pet_card.c         # custom View — your stats, animated dolphin
│   ├── scene_pair_nfc.c         # NFC handshake (listener OR poller, user picks)
│   ├── scene_battle.c           # custom View — fight animation + input loop
│   ├── scene_trade.c            # NFC pet-card swap
│   └── scene_collection.c       # browse traded pet cards
├── pet/
│   ├── pet_snapshot.c/h         # build snapshot from dolphin_stats() + save file
│   ├── battle_engine.c/h        # deterministic resolver, RNG, animation script
│   └── pet_save.c/h             # versioned save format, CRC
├── net/
│   ├── pairing.c/h              # NFC handshake → session ID + agreed freq
│   ├── link_subghz.c/h          # subghz_tx_rx_worker wrapper, framing layer
│   └── proto.h                  # packet defs: HELLO/READY/MOVE/RESULT/BYE
└── images/                      # FXBM sprites — pet forms, mood faces, FX
```

### Module responsibilities

- **`scenes/`** — UI only. Each scene has on_enter/on_event/on_exit. No game logic.
- **`pet/`** — pure logic, no GUI or radio dependencies. Battle engine is a function: `(snapshot_a, snapshot_b, seed, inputs[]) -> result[]`. Trivially unit-testable on host with `ufbt test`.
- **`net/`** — transport layer. `pairing` does NFC handshake → returns session params. `link_subghz` wraps `subghz_tx_rx_worker` with framing (seq/ack/CRC) and exposes a packet read/write API.

### Battle protocol (Sub-GHz, 60-byte packet ceiling)

| Opcode | Direction | Payload | Notes |
|---|---|---|---|
| `HELLO` | both | `{magic[2], proto_ver, snapshot_hash[4], nonce[4]}` | Sent simultaneously after NFC handshake |
| `READY` | both | `{snapshot_blob[~32]}` | Pet stats; both sides confirm hash |
| `MOVE` | both | `{round, input_choice, timestamp}` | Exchanged each round |
| `RESULT` | both | `{round, hp_delta, fx_id}` | Both sides compute identically; mismatch = abort |
| `BYE` | either | `{reason}` | Graceful close |

Frame envelope: `{seq, ack, opcode, payload, crc}`. CC1101 hardware CRC is on; we add seq/ack on top because the worker has no built-in retransmit. Region check (`furi_hal_region_is_frequency_allowed`) before any TX.

### Save format (v1)

```c
typedef struct {
    uint8_t  magic[4];      // "FCLB"
    uint8_t  schema_ver;    // 1
    uint8_t  pet_class;     // 0=Generalist, 1=Sniffer, 2=Tagger, 3=Payload
    uint16_t wins;
    uint16_t losses;
    uint32_t total_battles;
    uint32_t cards_owned_bitmap_lo;
    uint32_t cards_owned_bitmap_hi;
    uint32_t reserved[4];
    uint32_t crc32;
} __attribute__((packed)) FlipClubSave;
```

CRC32 over the struct minus the trailing CRC field. Backward-compat strategy: read schema_ver first, migrate forward. Never read into a struct without version check.

## 6. v1 scope (MVP)

- Pet Card screen reading dolphin stats live (and pubsub for level-up events)
- NFC pair → Sub-GHz battle → award real XP to winner
- Save file with W/L, class choice, traded-card collection bitmap
- One sprite tree per class (3 stages on stock, bridges for Momentum's lvl 5/10/20/30)
- Region-aware (433/868/915 selected by `furi_hal_region`)
- Single sprite per stage in v1 — class only changes art tint / pose, not full reskin

## 7. Out of v1 (v2+ ideas)

- Tournament / round-robin among 3+ Flippers in a room (frequency-hop coordinator)
- Sprite/class plugin packs loadable from `/ext/apps_assets/flipclub/packs/`
- Phone companion via existing BLE peripheral serial profile (stats viewer, brag screen, leaderboard sync)
- "Wild" battles vs. CPU pets seeded by a hash of nearby BLE/Sub-GHz noise — you battle the *room*

## 8. Risks & mitigations

| Risk | Mitigation |
|---|---|
| Dolphin XP cap (20/app/day stock) — battles past 3rd give no real XP | Soft message after cap hit: "Your dolphin is tired. Keep playing for fun; real XP resumes tomorrow." |
| Region check silently blocks TX in disallowed regions | Detect on app start, gracefully fall back to "NFC trade only" mode with explanatory screen |
| Sub-GHz collision when multiple flipClub games run nearby on same freq | NFC handshake negotiates a per-pair frequency from a ~6-channel pool; session ID gates packet acceptance |
| Save format drift between firmware updates breaks the dolphin read | We are read-only on `dolphin_stats()` (a public stable API), not on `/int/.dolphin.state`. Insulated. |
| Our own save format drift | Schema version byte from day one; migrate forward only |
| FAP RAM ceiling (~40–60 KB) with sprites | FXBM 1-bit + RLE; total sprite budget ≤ 12 KB. Stream from `/ext/apps_assets/` if needed. |
| Cheating (modified XP via direct file edit) | Out of scope — this is a friend-group toy, not ranked esports. Battle nonces prevent in-game cheating. |

## 9. Test plan

- **Battle engine** is a pure function: host-runnable unit tests via `ufbt test`. Exhaustive cases: equal stats, 30-vs-1 mismatch, all class matchups, all input combos, RNG seed determinism (same inputs always same output).
- **Save round-trip** test: write/read/CRC verify; deliberately corrupt CRC and confirm safe-default reload.
- **Protocol fuzz**: feed random bytes into the framing layer, assert no crash, no malformed-packet acceptance.
- **Manual integration**: two Flippers, three battle outcomes (clear win, clear loss, close), confirm both screens agree on result.

## 10. Open questions (pre-implementation)

- **Class identity**: do we let users *change* class later (cool-down, e.g., once per 100 XP earned), or is it permanent? Default assumption: permanent in v1, revisit after first playtest.
- **Async vs live**: NFC trade in v1 is purely a card collection. Should it carry a small "ghost battle" (stat snapshot fights yours offline)? Default: no in v1 — out-of-scope.
- **Sprite art**: do we draw original dolphin variants, or stylize with simple geometric overlays per class (cheaper, ships sooner)? Default: overlays for v1.

## 11. References

- `applications/services/dolphin/dolphin.h` — public stats API
- `applications/services/dolphin/helpers/dolphin_deed.{c,h}` — XP awarding
- `lib/subghz/subghz_tx_rx_worker.{c,h}` — peer Sub-GHz transport
- `applications/main/subghz/helpers/subghz_chat.c` — reference 2-Flipper app
- `lib/nfc/nfc_listener.h`, `lib/nfc/nfc_poller.h` — tap-to-trade APIs
- Prior art: `MrModd/Matagotchi` (FAP scene pattern), `EugeneSmile/PetADolphin` (dolphin_deed usage)
- Local: `~/projects/digimonwatch/TECHNICAL_ANALYSIS.md` may have reusable sprite/stat tables
