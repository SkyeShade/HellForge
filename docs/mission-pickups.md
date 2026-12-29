# Mission pickups: set what a pile pays

<!-- diataxis: how-to -->

**Mission Pickups** on the launcher's **Settings** page decides what a pile on the map pays when it is picked up: Forge
Credits, medals and requisition slips. It also decides how many samples a High-Value Pickup is worth: the Mutated Egg on
Terminid missions and the Confidential Data on Automaton missions, which a player carries out at extraction. The section
has two pages, and the page that is chosen counts.

## Set your own amounts

1. Open **Settings** and find **MISSION PICKUPS**.
2. Choose **CUSTOM PICKUPS**.
3. Type a new amount in a box. It is saved at once. An emptied box goes back to its default.
4. Start a session. Its pickups pay these amounts, and no mod changes them.

The section is locked while a session runs. Stop the session to change an amount.

Each box is one amount a pile can pay, and the percentage above it is how often a pile pays that amount. Which amount a
pile pays is fixed by the pile itself, so the percentages cannot be changed.

The **High-Value Pickups** boxes are different: each one pays all three, its common, rare and super samples.

Two buttons fill the page, and you can still edit any box after either one:

| Button | Sets |
| --- | --- |
| Default | HellForge's own amounts, and the live game's for High-Value Pickups. |
| Accelerated | Forge Credits 25, 50, 100 and 200; medals 2, 5 and 10; requisition 100, 250 and 500. A High-Value Pickup 8 common, 6 rare and 4 super samples. |

**DEFAULT PICKUPS** goes back to HellForge's own amounts and keeps yours for later. A new installation uses this page.

## Let a mod change them

Turn the mod on, on the Mods page, and choose **DEFAULT PICKUPS**. The page names each mod that is on and changes pickups.
To make such a mod, see [Mission rewards for mod authors](modding/rewards.md#pickups).

## What each kind pays

| Kind | Default amounts | How often |
| --- | --- | --- |
| Forge Credits | 10, 20, 50, 100 | 75%, 17%, 6%, 2% |
| Medals | 1, 2, 5 | 75%, 20%, 5% |
| Requisition | 50, 100, 200 | 75%, 20%, 5% |

An amount is capped per pile: 10,000 Forge Credits, 250 medals and 50,000 requisition. A profile holds no more medals
or requisition than that.

A High-Value Pickup pays 0 common, 4 rare and 2 super samples unless you change it. It pays when a player extracts with
it, and two players who each extract with one are paid for both. The most it can be set to is what a profile holds: 500
common, 250 rare and 100 super samples.

## In co-op

A High-Value Pickup pays every player in the squad, whoever carries it out. The host's settings decide how many samples,
as the host's game reports the mission.

Each player is paid, and shown, their own amounts, whoever picks the pile up. Every player's HellForge tells the lobby
its amounts, and tells it again when you change one.

A friend with an older HellForge does not send theirs. Their profile is still paid from their own settings, but their
game shows the amount of the player who picked the pile up. The same happens to a pile picked up in the first seconds
after a friend joins.

## The file

The installation's `mission-pickups.json` holds the page chosen (`custom`) and only the amounts you changed, numbered from 1
in the order of the boxes. Deleting it goes back to the default page and HellForge's own amounts.

```json
{ "custom": true, "forgeCredits": { "4": 150 }, "medals": { "3": 10 }, "highValue": { "common": 5, "super": 3 } }
```

The samples of a High-Value Pickup are in `highValue`, by name: `common`, `rare` and `super`.

When a pile pays, the backend writes the amount and which machine's settings it used to `mission-pickups.log` in the
session's evidence folder. For a High-Value Pickup it writes which item was carried out and its samples. A line that cannot
be written never stops the reward: the next one says how many are missing.
