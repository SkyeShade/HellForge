# Mission rewards

<!-- diataxis: how-to -->

This chapter is for mod authors who want to change the XP, requisition and medals a finished mission pays,
or what a pickup pays.

After reading it you will be able to:

- change mission rewards with a `hellforge-rewards.json` file, no code needed;
- tell players when your mod counts.

You should know [how mods run](concepts.md) first. [Mission rewards](../mission-rewards.md) explains how a mission's pay is
worked out and lists the values your mod starts from.

## Contents

- [When your values count](#when-your-values-count)
- [The file](#the-file)
- [The values](#the-values)
- [Pickups](#pickups)
- [Two mods, one value](#two-mods-one-value)
- [Test it](#test-it)
- [Limits](#limits)
- [Where to go next](#where-to-go-next)

## When your values count

Your mod changes the live game's values: the ones it sets, and no others. They count for every player who has the mod on
and **Settings > MISSION REWARDS** on **DEFAULT HELLDIVERS II REWARDS**, which a new installation uses. That page names your
mod and says how many values it sets. No mod changes the values on the custom page.

## The file

Put `hellforge-rewards.json` beside your mod's manifest, with only the values you change:

```json
{
  "format": 1,
  "rewards": {
    "prices": {
      "eradicate": { "experience": 25, "requisition": 125 },
      "timeLeft": { "experience": 2 },
      "sideObjective": { "experience": 75, "requisition": 300 }
    },
    "multipliers": { "10": 5, "11": 7.5 },
    "medals": { "11": [16, 20, 24] },
    "killPenalty": 15,
    "lostMissionPercent": 80
  }
}
```

A mod may hold this file alone, or beside code, stats or data. A player's own
[mission-rewards.json](../mission-rewards.md#the-file) has the same `rewards`, so you can try values on the custom page and
copy them into your mod.

## The values

| Field | Meaning | Takes |
|---|---|---|
| `format` | always `1` | |
| `prices` | what each thing the squad did is worth: `experience`, `requisition` or both, for the rows below | whole numbers, 0 to 100,000 |
| `multipliers` | what a difficulty, `"1"` to `"11"`, multiplies XP and requisition by | 0 to 100, decimals too |
| `medals` | the medals of a difficulty's missions, in order: 1 number on difficulties 1 and 2, up to 2 on 3 and 4, up to 3 from 5 on. A shorter list leaves the later missions as they are | whole numbers, 0 to 250 |
| `killPenalty` | the requisition each civilian or SEAF soldier killed by a Helldiver costs; `0` for none | a whole number, 0 to 999 |
| `lostMissionPercent` | the share of its XP and requisition a lost mission pays | a whole number, 0 to 100 |

The rows of `prices`:

| Row | Paid for |
|---|---|
| `mainObjective` | the main objective of every other mission, the same on each difficulty |
| `sideObjective` | each side objective |
| `hiveLord` | killing a Hive Lord, once a mission |
| `searchAndDestroy` | the main objective of a Search and Destroy (Blitz) mission, for each difficulty level |
| `eradicate` | the main objective of an Eradicate mission, for each difficulty level |
| `repelInvasion` | the main objective of Repel Invasion Fleet or a Terminid Control System mission, for each difficulty level |
| `rescue` | the main objective of Retrieve Essential Personnel, for each difficulty level |
| `timeLeft` | each 1% of the mission's time left |
| `diverExtracted` | each Helldiver extracted |
| `smallOutpost`, `mediumOutpost`, `largeOutpost`, `megaOutpost` | each outpost of that size destroyed |

A name that is not in these tables, a value out of range or a value set twice is a mistake: HellForge refuses the whole
file, and the launcher's Mods page says why. The mod's other parts still load. Comments and a comma after the last entry
are fine.

## Pickups

The same file can set what a pile on the map pays, in `pickups`, beside `rewards` or without it:

```json
{
  "format": 1,
  "pickups": {
    "forgeCredits": { "4": 150 },
    "medals": { "3": 8 }
  }
}
```

A pile pays one of its kind's amounts, numbered from 1. How often each comes is fixed:

| Kind | Default amounts, from 1 | How often | Takes |
|---|---|---|---|
| `forgeCredits` | 10, 20, 50, 100 | 75%, 17%, 6%, 2% | 0 to 10,000 |
| `medals` | 1, 2, 5 | 75%, 20%, 5% | 0 to 250 |
| `requisition` | 50, 100, 200 | 75%, 20%, 5% | 0 to 50,000 |

`highValue` sets the samples that a High-Value Pickup (Mutated Egg, Confidential Data) is worth when a player extracts with
it. It has names in place of numbers, and one pickup pays all three:

```json
{
  "format": 1,
  "pickups": { "highValue": { "common": 5, "super": 3 } }
}
```

| Name | Default | Takes |
|---|---|---|
| `common` | 0 | 0 to 500 |
| `rare` | 4 | 0 to 250 |
| `super` | 2 | 0 to 100 |

These count for every player who has the mod on and **Settings > MISSION PICKUPS** on **DEFAULT PICKUPS**, which a new
installation uses. No mod changes the amounts on the custom page. The two sections are apart: a player can use a mod's
pickups with rewards of their own.

## Two mods, one value

Mods apply in load order, value by value. When two set the same value to different numbers, the one that loads later,
higher on the Mods page, counts, and the Mods page names the conflict. Values only one of them sets all count.

To load after another mod, name it in your manifest's `loadAfter`
([load order](concepts.md#required-mods-and-load-order)).

## Test it

1. Copy your mod's folder into the installation's `mods` folder.
2. In the launcher, choose **Settings > MISSION REWARDS > DEFAULT HELLDIVERS II REWARDS**. The page should name your mod
   and how many values it sets.
3. Start a session and finish a mission.
4. Open the session's `backend/mission-rewards.log`. Its first lines name the mods whose values count, and each mission's
   line says what it paid.

## Limits

- Rewards are read when a session starts. A mod added or changed while the game runs counts from the next start.
- A mod cannot change the weapon's XP (always the same as the player's), the samples picked up one by one in a
  mission, or how often a pile pays each amount.
- When the game's report of a mission cannot be used, the mission pays a set amount, which a mod cannot change.
- A mission pays at most what a profile holds: 250 medals and 50,000 requisition.
- Each player's rewards are their own. A mod of rewards alone is per-player: friends do not need it, and it does not
  change the modlist code. It never changes what a friend earns, except for `highValue`: the host's counts for the squad.

## Where to go next

- `examples/mods/rewards-example` (in `app/sdk/examples/mods` once installed): a multiplier, medals, the price of a
  mission type and of time left, the penalty for kills, two pile amounts and the super samples of a High-Value Pickup.
- [Stats mods](stats-mods.md): weapon and stratagem numbers, also without code.
- [Debugging](debugging.md): where the launcher's and the backend's messages are.
