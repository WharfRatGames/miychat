# Gen 2 trading: protocol (draft, nothing below is built yet except `msgd/src/gen2.h`)

Same save-swap as Gen 1 (see `msgd/src/trade.h`, `server/trade.py`): each Miyoo edits its own `.srm`, the server only relays one Pokemon each way.

## Games and generations
`game` in every trade frame becomes one of `red blue yellow` (Gen 1) or `crystal` (Gen 2). `gold` / `silver` are reserved and refused until their save layout is checked on a real device.
The generation of a mon is implied by its game, so no new field is needed on `mon`:
- Gen 1 `mon`: 110 hex chars = 33 data + 11 OT + 11 nickname (unchanged).
- Gen 2 `mon`: 108 hex chars = 32 data + 11 OT + 11 nickname (`g2_mon`).
Server `mon_ok` picks the length from `game`, and checks species / level from the right byte.

## Versions and who may trade what
- `trade_hello {v:2, gens:[1,2]}`: v 2 = speaks Gen 2. `gens` = generations this Miyoo has a ROM for. The server keeps `(user, proto, gens)` in a table, so it also knows an offline friend.
- A Gen 2 offer to a friend whose last known proto is below 2 is refused up front with `trade_error friend_old` (same as today). A counter in a Gen 2 game against an offerer with proto 1 is refused with `bad_trade`.
- `trade_peer {who}` -> `trade_peer {who, gens}`: the app asks which generations a friend can receive, so the pick-a-Pokemon list can grey out rows that cannot go there. Friends only, rate limited.

## Cross-generation rules (Time Capsule)
Applied by the RECEIVER's msgd in `trade_prepare` (it has `their_game` already) and checked by the sender's app for greying:
- Gen 1 -> Gen 2: always allowed. Converted: internal species index -> dex number, DV nibbles kept (Special DV serves both Special stats), stat exp kept, PP kept, held item none, friendship 70, caught data 0, level kept, text copied (same alphabet).
- Gen 2 -> Gen 1: only if species <= 151, no held item, every move id <= 165, not an egg. Converted back the same way; Gen 1 needs type bytes and catch rate (tables), and current HP is set to full from the Gen 1 stat formula (`g1_calc_stats`).
- Same generation: copied as is; Gen 2 trade evolutions (Kadabra... and the item ones: Onix/Scyther Metal Coat, Poliwhirl/Slowpoke King's Rock, Seadra Dragon Scale, Porygon Up-Grade; the item is used up) happen at the receiver.
- A mon that cannot go to the friend's game is shown to the friend as "cannot receive" with Decline only; Decline sends `trade_cancel` with reason, the sender sees why.

## msgd <-> app additions
- `trade_games`: entries get `"gen":1|2`; Crystal listed when its ROM exists.
- `trade_mons {v, from, for}`: `for` = the friend's game or generation; each mon gets `"no":"gen2_only|item|move|egg|mail"` when it cannot go there (empty = fine). Rows also carry `"item": <id>, "itemname": "King's Rock"`.
- `trade_status.get` and `dest`: unchanged. Gen 2 arrivals always `dest:"box"` for now (party arrival needs a Gen 2 base-stat table).
- New `trade_notready` / `trade_error` reasons: `gen_mismatch` (cannot convert), `held_item`, `egg`, `mail`, `unsupported_game`, `bad_layout`.

## Both players confirm (protocol 3)
After the answering player picks a Pokemon, BOTH sides get a final confirm screen; nothing is prepared or written until both have pressed Trade.
- `trade_hello {v:3}` = this Miychat shows that screen. `trade_counter` -> the offerer (as before); `trade_review {tid,with,mine,theirs,game,their_game}` -> the answerer.
- Each sends `trade_confirm {tid[,dest]}`, in any order. The first one gets `trade_await {tid,who}` (screen: "Waiting for X to confirm", Cancel still works), the other gets `trade_confirmed {tid,by}` (its confirm screen says "X has confirmed"). Both confirmed: `trade_prepare` to both, as before.
- An answerer on an older Miychat (v < 3) has no such screen: the server counts it as confirmed when it picks, so the offerer's confirm is enough (old behaviour).
- Reconnects: the offerer gets `trade_counter` (+ `trade_await` if it had confirmed); the answerer gets `trade_review` again when it says hello, `trade_await` if it had confirmed. Database: `trades.a_ok / b_ok` (added automatically to an existing database).

## The trade scene
The existing link-beam scene (`scr_trade.c`, shown on `trade_status go`) is reused unchanged for Gen 2. It only needs a generation-aware species name and evolution lookup (`mon_species`, `mon_evo`, `g1n_name`), including the held-item evolutions. Animated mockup: https://claude.ai/artifact/4ra3ug4w4Jd4PvLCffShMV

## Not in this step
Gold/Silver, party arrival for Gen 2, Gen 3. Server and app work starts after the mockup (artifact L7y3kuaUabPWZKp9RduTKT) is approved.
