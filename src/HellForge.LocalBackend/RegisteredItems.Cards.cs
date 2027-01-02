using System.Text.Json;

namespace HellForge.LocalBackend;

// A weapon's customize screen (game.dll 0x1493770) has a card for each unlock and reward of its mastery package, on five
// panels. The game's list holds 64 of them and a longer one writes over the screen's own fields; the mod loader's
// (customize_list.c) shows 127, 64 on one panel. So a weapon takes the mods' attachments and patterns that fit beside its
// base's own cards, in the order mods added them, and the same ones stay out on every start.
public sealed partial class RegisteredItems
{
    public const int CustomizeCards = 64, LongerCustomizeCards = 127, PanelCards = 64;

    // The game's customization items by the panel they are on (the item's slot, 1 to 5; build 25480438). Its ammo, internals
    // and triggers (slots 6 to 9) have no panel and are no weapon's unlocks, but a mod's copy of one takes a card like any.
    static readonly uint[][] PanelItems =
    [
        [ // Underbarrel
            362157, 430916676, 796607639, 1041788703, 1820737569, 1896165189, 2537525017, 2569155200, 2689711979, 2898351644, 2934027845, 3207983096,
            3289107107, 3441477456, 3444949128, 3651359518, 4120049637, 4228274624, 4238472878,
        ],
        [ // Optics
            70755494, 245428325, 461255937, 841650739, 1181917201, 1184838873, 1485903299, 1514045116, 1713239419, 1742775424, 1941667008,
            2003229240, 2702146973, 3073392033, 3708752448, 3885038159, 3905063732,
        ],
        [ // Paint
            1184973026, 1535866827, 1561483157, 1744913886, 2163992125, 2193826825, 2406718068, 2489864848, 2532555742, 3096671213, 3171207820,
            3320985152,
        ],
        [ // Muzzle
            75735786, 118922575, 148015057, 175121524, 209531742, 323107926, 360207025, 381269619, 434373787, 752239949, 816408359, 1271084501,
            1317769276, 1351960918, 1433662981, 1552485845, 1589856681, 1671087940, 1726804450, 2370477132, 2414856036, 2448310703, 2572716802,
            2806539264, 2812212958, 2909392648, 3432499358, 3495923668, 3596468569, 3694088764, 3865195268, 3894387290, 3910662043, 3991914513,
            4006988227, 4116140902, 4154150866,
        ],
        [ // Magazine
            28539884, 145688603, 292456975, 342335342, 510429706, 729386491, 871017061, 968619308, 1023838150, 1168224318, 1206147961, 1329537565,
            1331505398, 1393691251, 1399218880, 1445040833, 1450370231, 1606167690, 1681023692, 1764666355, 1794183093, 1794406941, 1814005482,
            1868939925, 1891970284, 1912336268, 1942625118, 2085726026, 2173281941, 2212187482, 2272725875, 2276900410, 2373844328, 2682524333,
            2834861985, 2927341039, 2993266867, 3072203841, 3086651645, 3170853794, 3296677822, 3396852888, 3448072094, 3574620973, 3693795869,
            3738457401, 3746501410, 3749613112, 3836459766, 3950366798, 4090552121, 4191776064,
        ],
    ];

    static readonly Dictionary<uint, int> Panels = PanelItems.SelectMany((ids, panel) => ids.Select(id => (id, panel))).ToDictionary(x => x.id, x => x.panel);

    // The cards each weapon has so far: its base's, those of the paints the mod loader gives it, and the mods' taken in.
    sealed class CardRoom(Vanilla? game, IReadOnlyList<Item> admitted, IReadOnlyList<uint> paintItems, int cards)
    {
        readonly Dictionary<uint, (int All, int[] Panels)> used = [];
        readonly Dictionary<uint, uint> bases = admitted.Where(i => i.IsWeapon).GroupBy(i => i.MixId).ToDictionary(g => g.Key, g => g.First().CopyOf);

        // Why a copy of this item has no card left on a weapon, or null. No limit without the vanilla catalogue (Source).
        public string? Full(uint weapon, uint copyOf)
        {
            if (game == null) return null;
            var (all, panels) = Used(weapon);
            if (all >= cards) return $"weapon {weapon}'s customize screen shows {cards} cards, and they are taken";
            return Panels.TryGetValue(copyOf, out var panel) && panels[panel] >= PanelCards
                ? $"a panel of weapon {weapon}'s customize screen shows {PanelCards} cards, and they are taken" : null;
        }

        public void Take(uint weapon, uint copyOf)
        {
            if (game == null) return;
            var (all, panels) = Used(weapon);
            if (Panels.TryGetValue(copyOf, out var panel)) panels[panel]++;
            used[weapon] = (all + 1, panels);
        }

        (int All, int[] Panels) Used(uint weapon)
        {
            if (used.TryGetValue(weapon, out var have)) return have;
            used[weapon] = (0, new int[PanelItems.Length]);
            var source = bases.GetValueOrDefault(weapon, weapon);
            foreach (var item in (game!.ChildItems.GetValueOrDefault(source) ?? []).Where(Panels.ContainsKey)) Take(weapon, item);
            if (!game.Mastery.ContainsKey(source) && (paintItems.Contains(weapon) || paintItems.Contains(source)))
                foreach (var paint in GamePaints) Take(weapon, paint);
            return used[weapon];
        }
    }

    // The cards a weapon's customize screen shows this session: more only when the mod loader says it holds the longer
    // list ("customizeCards", written once it is in place). No word of it is the game's 64.
    static int CustomizeCardsIn(byte[] file)
    {
        if (file.Length == 0) return CustomizeCards;
        try
        {
            using var document = JsonDocument.Parse(file);
            return document.RootElement.TryGetProperty("customizeCards", out var cards) && cards.TryGetInt32(out var count) && count >= LongerCustomizeCards
                ? LongerCustomizeCards : CustomizeCards;
        }
        catch (Exception error) when (error is JsonException or InvalidOperationException) { return CustomizeCards; }
    }
}
