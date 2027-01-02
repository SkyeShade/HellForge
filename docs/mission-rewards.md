# Mission rewards: what your missions pay, and how to change it

<!-- diataxis: how-to -->

A finished mission pays XP, requisition and medals, worked out from what the squad did, as the live game does. You can
set your own values for all of it, or let a mod change them.

## Set your own values

1. In the launcher, open **Settings** and find **MISSION REWARDS**, under **MULTIPLAYER**.
2. Choose **CUSTOM HELLDIVERS II REWARDS**.
3. Type a new value in a box. It is saved at once. An emptied box goes back to the live game's value.
4. Start a session. Your missions pay by these values, and no mod changes them.

**Default** puts every box back to the live game's values. **Accelerated** fills the page with
[higher ones](#accelerated). You can still edit any box after either one. The section is locked while a session runs:
stop the session to change a value.

**DEFAULT HELLDIVERS II REWARDS** goes back to the live game's values and keeps yours for later. A new installation uses
this page.

## Let a mod change them

Turn the mod on, on the Mods page, and choose **DEFAULT HELLDIVERS II REWARDS**. The page names each mod that is on and
changes rewards. The mod's values replace the live game's, and the rest stay as they are. To make such a mod, see [Mission rewards for mod authors](modding/rewards.md).

## What a mission pays

The mission's XP and requisition are the sum of these rows, times the difficulty's multiplier:

| Row | XP | Requisition |
| --- | --- | --- |
| Search and Destroy, for each difficulty level | 25 | 125 |
| Eradicate, for each difficulty level | 20 | 100 |
| Repel Invasion (Invasion Fleet and TCS Mission), for each difficulty level | 25 | 125 |
| Rescue, for each difficulty level | 25 | 125 |
| Flat-Reward Missions | 100 | 500 |
| Each side objective | 50 | 200 |
| A Hive Lord killed | 222 | 0 |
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
- The first five rows are the main objective, by the mission's type. Rescue is Retrieve Essential Personnel. Flat-Reward
  Missions are all the others, and pay the same on every difficulty before the multiplier.
- The time bonus needs at least one Helldiver to extract.
- Difficulty 11 is not in the live game, so its values are HellForge's own.
- If the game's report of a mission cannot be used, the mission pays a set amount for its difficulty. These values do not
  change that amount.
- A mission pays at most what a profile holds: 250 medals and 50,000 requisition.

HellForge has no contact with the live game's server. The prices of time, extraction and outposts are in the game
itself. The others are what players recorded from the live game.

## Accelerated

The **Accelerated** button raises the multipliers and medals:

| Difficulty | Multiplier | Medals for missions 1, 2 and 3 |
| --- | --- | --- |
| 1 | 1 | 2 |
| 2 | 1.5 | 4 |
| 3 | 2 | 6, 8 |
| 4 | 2.5 | 8, 10 |
| 5 | 3 | 10, 12, 14 |
| 6 | 3.5 | 13, 15, 18 |
| 7 | 4 | 16, 19, 22 |
| 8 | 5 | 20, 24, 28 |
| 9 | 6 | 25, 30, 35 |
| 10 | 8 | 30, 35, 40 |
| 11 | 10 | 40, 50, 60 |

A civilian or SEAF soldier killed takes 10 requisition in place of 25. Four XP prices change too: a light outpost gives
10, a medium one 20, a heavy one 30, and each Helldiver extracted 10.

## The file

The installation's `mission-rewards.json` holds only the values you changed. Deleting it goes back to the default page and
the live game's values.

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

[The names and their limits](modding/rewards.md#the-values) are the same as in a mod's file. A value that cannot be read
is left at its default, and the session's `backend/mission-rewards.log` says why.

## In co-op

Each player's own PC pays them, by their own values: the host's settings and mods never change what a friend earns.
The results screen shows each player their own numbers too. If a friend's game shows the host's instead, their profile
still gets their own ([how it works](multiplayer-in-game.md#mission-results-in-co-op)). Players who are not Steam friends
are paid the same way.

## See what a mission paid

Each session's `backend/mission-rewards.log` says whose values count, then what each mission paid.
A line that cannot be written never stops the reward: the next one says how many are missing.
