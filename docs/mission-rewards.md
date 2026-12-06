# Mission rewards: set what each difficulty pays

<!-- diataxis: how-to -->

**Mission Rewards** on the launcher's **Settings** page sets what a won mission pays on each difficulty, D1 to D11:
medals, mission XP and requisition. The boxes start at HellForge's own values.

## Change a reward

1. Open **Settings** and find **MISSION REWARDS**, under **MULTIPLAYER**.
2. Type a new value in a difficulty's row. It is saved at once.
3. Finish a mission. A change applies to the next mission.

The section is locked while a session runs. Stop the session to change a value.

## Presets

| Button | Sets |
| --- | --- |
| Default Progression | HellForge's own values. |
| Accelerated Progression | About double the medals and XP, and 400 requisition more per difficulty step: D1 pays 2 medals, 200 XP and 400 requisition, D11 pays 50, 5000 and 10000. |

A preset replaces all 33 values, and you can still edit any box after it. An emptied box goes back to its default.

## What each value does

| Value | Pays |
| --- | --- |
| Medals | Medals for a won mission. |
| Mission XP | Your level's XP. A lost mission pays half, and each completed objective adds 50. |
| Requisition | Requisition slips for a won mission. |

Values are capped at what a profile holds: 250 medals, 50,000 requisition.

## The file

The installation's `mission-rewards.json` holds only the values you changed. Deleting it restores the defaults.

```json
{ "difficulties": { "10": { "medals": 12, "experience": 1800 } } }
```
