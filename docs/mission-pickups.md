# Mission pickups: set what a pile pays

<!-- diataxis: how-to -->

**Mission Pickups** on the launcher's **Settings** page decides what a pile on the map pays when it is picked up: Forge
Credits, medals and requisition slips. It has two pages, and piles pay by the page that is chosen.

## Set your own amounts

1. Open **Settings** and find **MISSION PICKUPS**.
2. Choose **CUSTOM PICKUPS**.
3. Type a new amount in a box. It is saved at once. An emptied box goes back to its default.
4. Start a session. Its piles pay these amounts, and no mod changes them.

The section is locked while a session runs. Stop the session to change an amount.

Each box is one amount a pile can pay, and the percentage above it is how often a pile pays that amount. Which amount a
pile pays is fixed by the pile itself, so the percentages cannot be changed.

Two buttons fill the page, and you can still edit any box after either one:

| Button | Sets |
| --- | --- |
| Default | HellForge's own amounts. |
| Accelerated | Forge Credits 25, 50, 100 and 200; medals 2, 5 and 10; requisition 100, 250 and 500. |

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

## In co-op

The HellForge of the player who picks a pile up answers the game with its own amount for every player named. Each
other player's HellForge then pays that player's profile from its own settings, so players with different amounts keep
different totals.

## The file

The installation's `mission-pickups.json` holds the page chosen (`custom`) and only the amounts you changed, numbered from 1
in the order of the boxes. Deleting it goes back to the default page and HellForge's own amounts.

```json
{ "custom": true, "forgeCredits": { "4": 150 }, "medals": { "3": 10 } }
```

When a pile pays, the backend writes the amount and which machine's settings it used to `mission-pickups.log` in the
session's evidence folder. A line that cannot be written never stops the reward: the next one says how many are missing.
