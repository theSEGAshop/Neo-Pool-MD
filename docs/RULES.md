# Neo-Pool game modes: rules as implemented

All modes play on the same 7 ft table and physics. English 8-ball is the original Neo Geo engine
(src/rules.c), passed through unchanged; every other mode is src/modes.c (host tests:
`make -C tests modes`, 69 checks + 20 CPU-v-CPU games per mode). "Kitchen" means behind the baulk line
(the head string on this table). Ball in hand "anywhere" is the whole table; "kitchen" is behind the line.

General (all numbered-ball modes, WPA General Rules): a foul is a scratch (cue ball pocketed or off),
no ball hit, or no ball pocketed and no ball reaching a cushion after the contact. A legal shot that
pockets a ball (of yours, where it matters) continues the visit. Stalemate: 40 shots without a pot
re-racks and the original breaker breaks again (scores kept in 14.1 and one pocket).

| Mode | Source | Rules played |
|---|---|---|
| English 8-ball | Original Neo Geo engine (EPA/Blackball style) | Reds v yellows, then the black. Title options: ball in hand on/off, 1 or 2 shots after a foul, black on the break respot/re-rack. |
| US 8-ball | WPA rules of play, 8-ball (wpapool.com/rules-of-play) | Solids v stripes; the table is open until a legal pot picks your group (the first ball down). Break: a pot or 4 balls to a cushion, or it is an illegal break (re-rack, the other player breaks). 8 on the break is spotted. Fouls: ball in hand anywhere (behind the line after a break scratch). 8 early or on a foul loses. |
| 9-ball | WPA 9-ball | Hit the lowest ball first; pot the 9 legally to win (combinations count, also on the break). Break: a pot or 4 balls to a cushion. Push-out on the shot after the break (B + A); the opponent then plays on (A) or passes it back (C). Fouls: ball in hand anywhere; a 9 potted on a foul is spotted. Three fouls in a row lose (option). |
| 10-ball | WPA 10-ball | As 9-ball, with the 10 and a 4-row rack, but call shot: ball and pocket are called (the focused ball, C cycles; its obvious pocket is called for you, B + C calls another) and that ball must go in that pocket. A pot of an uncalled ball or in an uncalled pocket ends the visit and gives the opponent the option to play or pass. The 10 on the break is spotted; the 10 in on an uncalled shot is spotted. |
| 7-ball | Wikipedia "Seven-ball"; WPA 9-ball fouls and push-out | Balls 1-7 in a hexagon, the 7 in the centre; lowest ball first; pot the 7 to win. |
| Rotation 61 | WPA rotation | Lowest ball first; every legally potted ball scores its number; first to 61 wins (the higher score if the table is cleared). A foul scores nothing and the balls potted on it are spotted. |
| Straight pool 14.1 | WPA 14.1 continuous | Call ball and pocket (the focused ball and its obvious pocket, B + C for another); a point a ball, but only when the called ball goes in the called pocket (else no point, the ball is spotted, and the visit ends). Opening break: a called pot, or the cue ball and 2 object balls to a cushion, or -2 and the opponent plays. Foul: -1, potted balls spotted; third foul in a row: -15 more, all 15 re-racked, the offender breaks. With one ball left the other 14 are re-racked (the last ball and the cue ball are moved off the rack area if they are in it). First to 25/50/75/100/150. |
| One pocket | CSI/BCAPL rules; onepocket.org rules | Each player owns one foot corner pocket (P1 bottom-right, P2 top-right). A ball in your pocket scores for you, in the opponent's for them; balls in the other four pockets are spotted at the end of the visit. Foul: -1 (a ball owed), balls in your own pocket on that shot spotted. First to 8 (or 6/4); three fouls lose (option). |
| Cut-throat | 2002 BCA/WPA cut-throat rules (billiardsforum.com) | 3 players; the groups are 1-5, 6-10 and 11-15, chosen as on an open table (BCA): pots on the break choose nothing; the first player to pot legally after the break chooses any of the three, the second player to pot chooses from the two left, the third gets the last (automatic when only one choice is left; the CPU takes the group with most balls left). Keep yours, pot theirs: the first ball hit must be an opponent's (with no group yet, any ball). Break: a pot or 4 balls to a cushion, else re-rack and the next player breaks. Foul: the opponents' balls potted on it come back, plus one ball of each opponent's group (they can come back into the game). Last player with a ball on the table wins. |
| Killer | Pub rules (billiardsforum.com, thepoolhub.com, interleague.com) | 2-4 players, 1-5 lives. One shot each: pot any ball or lose a life (a scratch always costs a life). After a pot (or a miss) the next player plays the cue ball from where it stopped; only a scratch (cue ball potted or off the table) gives the next player ball in hand behind the line. Nothing down on the break: break again for free. When the table is empty it is re-racked. Last player with lives wins. |
| 3-ball | Wikipedia "Three-ball"; qbilliardshtx.com rules | 1-4 players, 3 balls in a triangle. Clear the rack in the fewest strokes: every shot (the break too) is a stroke, a scratch or a miss of every ball is a penalty stroke. A player's rack ends when cleared or at the stroke limit (6-20). Fewest strokes wins. |
| Practice | - | One player, no fouls: 15 balls, the 9-ball diamond or 3 balls; shots counted. A scratch gives ball in hand anywhere. |

Simplifications (deliberate)
- Obvious shots (WPA 1.6): the obvious pocket for the called ball is always called unless the
  player calls another with B + C; there is no separate "uncalled obvious shot" case.
- The baulk line is the head string; the kitchen is behind it.
- The CPU always plays on after a push-out or an uncalled ball (it never passes back).
- The balls on the table carry no numbers (8x8 sprites); the HUD shows the ball on ("ON THE 3",
  "CALL 7", "BALL 2/9") with its ball icon, and the players' groups as icons.
- Killer and 3-ball have at most 4 players.

Not included
- Bank pool (needs reliable bank detection and a CPU that plans banks), golf pool, last pocket,
  Chicago, snooker (different table/balls). The Blackball/EPA differences are covered by the
  English 8-ball options.
