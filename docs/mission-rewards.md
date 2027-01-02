# Mission rewards: what your missions pay, and how to change it

<!-- diataxis: how-to -->

A finished mission pays XP, requisition and medals, worked out from what the squad did, as the live game does. You can
set your own values for all of it, or let a mod change them.

## Set your own values

1. Close the game and stop the session.
2. Create `mission-rewards.json` in the installation's folder, with `custom` on and only the values you change:

   ```json
   {
     "custom": true,
     "rewards": {
       "prices": { "timeLeft": { "experience": 2 } },
       "multipliers": { "11": 7.5 },
       "medals": { "11": [16, 20, 24] },
       "killPenalty": 15,
       "lostMissionPercent": 80
     }
   }
   ```

3. Start a session. Your missions pay by these values, and no mod changes them.

With `custom` off or left out, your values are kept but not used. Deleting the file goes back to the live game's values.
[The names and their limits](modding/rewards.md#the-values) are the same as in a mod's file. A value that cannot be read
is left at its default, and the session's `backend/mission-rewards.log` says why.

## Let a mod change them

Turn the mod on, on the Mods page, and leave `custom` off. The mod's values replace the live game's, and the rest stay as
they are. To make such a mod, see [Mission rewards for mod authors](modding/rewards.md).

## What a mission pays

The mission's XP and requisition are the sum of these rows, times the difficulty's multiplier:

| Row | XP | Requisition |
| --- | --- | --- |
| Main objective of a flat-reward mission | 100 | 500 |
| Each side objective | 50 | 200 |
| A Hive Lord killed | 222 | 0 |
| Search and Destroy missions, per difficulty level | 25 | 125 |
| Eradicate missions, per difficulty level | 20 | 100 |
| Repel Invasion missions, per difficulty level | 25 | 125 |
| Rescue missions, per difficulty level | 25 | 125 |
| Each civilian or SEAF soldier killed by a Helldiver | 0 | -25 |
| Each 1% of mission time left | 1 | 4 |
| Each Helldiver extracted | 20 | 50 |
| Each light, medium, heavy outpost, mega nest or fortress | 5, 10, 20, 40 | 50, 100, 150, 200 |

Medals are not multiplied. They depend on the difficulty and on how many missions of the operation you have won:

| Difficulty | Multiplier | Medals for missions 1, 2 and 3 |
| --- | --- | --- |
| 1 | 1 | 1 |
| 2 | 1 | 2 |
| 3 | 1.25 | 2, 4 |
| 4 | 1.5 | 3, 5 |
| 5 | 1.75 | 4, 6, 8 |
| 6 | 2 | 5, 7, 9 |
| 7 | 2.5 | 6, 8, 10 |
| 8 | 3 | 7, 10, 12 |
| 9 | 3.5 | 8, 11, 14 |
| 10 | 4 | 9, 12, 15 |
| 11 | 6 | 14, 17, 20 |

A won D10 mission with four side objectives, four Helldivers extracted, 40% of the time left and eight outposts (two
light, three medium, two heavy, one mega) adds up to 540 XP and 2,560 requisition. Times 4, it pays 2,160 XP and 10,240
requisition.

- Your weapon earns the same XP as you do. Samples are paid as you collect them.
- A lost mission still pays for what the squad did, without medals. Time left counts only when the game reports it.
  `lostMissionPercent` lowers that.
- Killing civilians and SEAF soldiers can take all of a mission's requisition, but nothing you already have. The game
  shows the penalty as it happens and on the results screen, before the multiplier. At 0 it shows nothing.
  A mission's requisition never goes below 0, and its XP and medals stay.
- Search and Destroy, Eradicate, Repel Invasion and Rescue missions pay their main objective for each difficulty level. The
  Terminid Control System missions are Repel Invasion here, and Rescue is Retrieve Essential Personnel.
- The time bonus needs at least one Helldiver to extract.
- Difficulty 11 is not in the live game, so its values are HellForge's own.
- If the game's report of a mission cannot be used, the mission pays a set amount for its difficulty. These values do not
  change that amount.
- A mission pays at most what a profile holds: 250 medals and 50,000 requisition.

HellForge has no contact with the live game's server. The prices of time, extraction and outposts are in the game
itself. The others are what players recorded from the live game.

## In co-op

Each player's own PC pays them, by their own values: the host's settings and mods never change what a friend earns. A
friend's results screen may show the host's numbers, but their profile gets their own. Players who are not Steam friends
are paid the same way.

## See what a mission paid

Each session's `backend/mission-rewards.log` says whose values count, then what each mission paid.
A line that cannot be written never stops the reward: the next one says how many are missing.
