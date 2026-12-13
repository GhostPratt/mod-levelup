# Level Up Chaos Rewards

## Description

This module rewards your players with a random item from the database every time their level
changes. This is part 1 of some upcoming Chaos focused mods.

## How it works

- Each level change gives one random item from `item_template`, as a full stack. That includes
  a level going down and a GM changing the level.
- What fits goes into the bags.
- The reward, or the part of a stack that does not fit, is mailed to the character when
  `levelup.MailWhenBagsFull` is on. The mail arrives at once.
- Random bots (mod-playerbots) never get the mail. With full bags they get nothing. Alt bots
  and self-bots get the mail like any player.
- A unique or limited item the character cannot hold more of is dropped, not mailed.

### Random enchants

With [mod-random-enchants-enhanced](https://github.com/GhostPratt/mod-random-enchants-enhanced)
in the same source tree and `RandomEnchants.OnLevelUpReward = 1` in its config, weapon and armor
rewards roll random enchants. A reward in the bags rolls there. A mailed reward rolls before it
is mailed, so its enchants show in the mail.

## Configuration

See `conf/mod_levelupchaos.conf.dist`. `.reload config` applies changes to every setting.

| Setting | Default | Description |
|---------|---------|-------------|
| `levelup.Enable` | 1 | Give a random item on every level change |
| `levelup.MailWhenBagsFull` | 1 | Mail the reward, or the part of a stack that does not fit, when the bags are full (not to random bots) |
| `levelup.MailSubject` | `Level-up reward` | Subject of that mail |
| `levelup.MailBody` | `Your bags were full, so your level-up reward was mailed to you.` | Body of that mail |

The mail comes from the character itself with GM stationery. When it expires, it is deleted with
its item, not returned.

## GM command

`.lu itemsel` (administrators) gives the GM's own character a reward under the same rules. It
cannot be used in combat or from the console.

## Requirements

mod-levelup requires:

- AzerothCore v4.0.0+

Optional:

- [mod-random-enchants-enhanced](https://github.com/GhostPratt/mod-random-enchants-enhanced),
  for random enchants on rewards. Without it, or with an older copy of it, rewards do not roll.
- mod-playerbots, to tell random bots apart. Without it, no character counts as a random bot.

## Installation

```
1) Simply `git clone` the module under the `modules` directory of your AzerothCore source or copy paste it manually.
2) Re-run cmake and launch a clean build of AzerothCore.
3) Copy `conf/mod_levelupchaos.conf.dist` to your config directory as `mod_levelupchaos.conf` and adjust as needed.
```

## Credits

* [GhostPratt](https://github.com/GhostPratt) (author of the module)
* AzerothCore: [repository](https://github.com/azerothcore) - [website](http://azerothcore.org/) - [discord chat community](https://discord.gg/PaqQRkd)
