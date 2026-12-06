using System.Text.Json.Nodes;

namespace HellForge.Core;

public enum NeedKind { Missing, Off, Version, Order, Cycle }

// One unmet need of Mod's manifest (ModNeeds), on the other mods named. FixOrder is a new Mods page order, top first,
// that moves Mod to meet it, or null when no move can (a cycle, another group).
public sealed record NeedProblem(string Mod, NeedKind Kind, IReadOnlyList<string> Others, string Text, IReadOnlyList<string>? FixOrder = null)
{
    // For HellForge.Cli's mods (docs/external-launchers.md "Mod dependencies").
    public JsonObject Json() => new()
    {
        ["kind"] = Kind.ToString().ToLowerInvariant(), ["mods"] = new JsonArray([.. Others.Select(o => (JsonNode?)o)]), ["text"] = Text,
        ["fixOrder"] = FixOrder == null ? null : new JsonArray([.. FixOrder.Select(o => (JsonNode?)o)])
    };
}

// What the enabled mods' manifests need of each other in the Mods page's order (ModCatalog.Ordered, top first; the top
// mod loads last). The answers are warnings for the Mods page, the Console and HellForge.Cli: nothing here blocks a
// launch or saves an order. Only the player's click on a fix does (ModSettings.SetOrder).
public static class ModDependencies
{
    public static List<NeedProblem> Check(IReadOnlyList<ModManifest> topFirst)
    {
        var byId = topFirst.ToDictionary(m => m.Id, StringComparer.Ordinal);
        var problems = new List<NeedProblem>();
        foreach (var mod in topFirst.Where(m => m.Enabled))
            foreach (var need in mod.Needs.Requires)
                if (Unmet(mod, need, byId.GetValueOrDefault(need.Id)) is { } problem) problems.Add(problem);
        var edges = Edges(topFirst, byId);
        var place = topFirst.Select((m, i) => (m.Id, i)).ToDictionary(x => x.Id, x => x.i, StringComparer.Ordinal);
        var cycles = Cycles(edges).Select(c => c.OrderBy(id => place[id]).ToList()).ToList();
        foreach (var cycle in cycles)
            foreach (var id in cycle)
            {
                var others = cycle.Where(o => o != id).ToList();
                var names = others.Select(o => byId[o].Name).ToList();
                var circle = names.Count == 1 ? $"{byId[id].Name} and {names[0]} each need to load after the other, so no order meets both"
                    : $"{byId[id].Name}, {string.Join(", ", names[..^1])} and {names[^1]} need to load after each other in a circle, so no order meets them all";
                problems.Add(new(id, NeedKind.Cycle, others, circle + ". Tell their authors; HellForge loads them in the page's order."));
            }
        foreach (var edge in edges.Where(e => place[e.Late] > place[e.Early] && !cycles.Any(c => c.Contains(e.Late) && c.Contains(e.Early))))
            problems.Add(OrderProblem(edge, topFirst, byId, edges, cycles));
        return problems;
    }

    // A requirement the installed mods do not meet, or null.
    static NeedProblem? Unmet(ModManifest mod, ModRequirement need, ModManifest? other)
    {
        var range = need.AnyVersion ? "" : " " + need.Range;
        if (other == null)
            return new(mod.Id, NeedKind.Missing, [need.Id], $"{mod.Name} needs {need.Id}{range}, which is not installed or could not be loaded.");
        if (!other.Enabled)
            return new(mod.Id, NeedKind.Off, [need.Id], $"{mod.Name} needs {other.Name}{range}, which is switched off.");
        if (need.AnyVersion) return null;
        if (!ModVersion.TryParse(other.Version, out var installed))
            return new(mod.Id, NeedKind.Version, [need.Id], $"{mod.Name} needs {other.Name}{range}; the installed version, {other.Version}, is not a number HellForge can compare.");
        return need.Accepts(installed) ? null
            : new(mod.Id, NeedKind.Version, [need.Id], $"{mod.Name} needs {other.Name}{range}; {other.Version} is installed.");
    }

    // Late must load after Early (sit above it on the page); Declared is the mod whose manifest says so, the one a fix
    // moves. Only between enabled mods: a mod that is off loads nowhere. A need both mods state is one edge.
    readonly record struct Edge(string Late, string Early, string Declared);

    static List<Edge> Edges(IReadOnlyList<ModManifest> topFirst, Dictionary<string, ModManifest> byId)
    {
        bool On(string id) => byId.TryGetValue(id, out var m) && m.Enabled;
        var edges = new List<Edge>();
        foreach (var mod in topFirst.Where(m => m.Enabled))
        {
            edges.AddRange(mod.Needs.LoadAfter.Where(On).Select(early => new Edge(mod.Id, early, mod.Id)));
            edges.AddRange(mod.Needs.LoadBefore.Where(On).Select(late => new Edge(late, mod.Id, mod.Id)));
        }
        return edges.DistinctBy(e => (e.Late, e.Early)).ToList();
    }

    // The groups of mods whose needs go round in a circle (strongly connected, Tarjan).
    static List<List<string>> Cycles(List<Edge> edges)
    {
        var next = edges.GroupBy(e => e.Late).ToDictionary(g => g.Key, g => g.Select(e => e.Early).ToList(), StringComparer.Ordinal);
        var index = new Dictionary<string, int>(StringComparer.Ordinal);
        var low = new Dictionary<string, int>(StringComparer.Ordinal);
        var stack = new Stack<string>();
        var cycles = new List<List<string>>();
        void Visit(string id)
        {
            index[id] = low[id] = index.Count;
            stack.Push(id);
            foreach (var to in next.GetValueOrDefault(id) ?? [])
                if (!index.ContainsKey(to)) { Visit(to); low[id] = Math.Min(low[id], low[to]); }
                else if (stack.Contains(to)) low[id] = Math.Min(low[id], index[to]);
            if (low[id] != index[id]) return;
            var group = new List<string>();
            string member;
            do { member = stack.Pop(); group.Add(member); } while (member != id);
            if (group.Count > 1) cycles.Add(group);
        }
        foreach (var id in edges.SelectMany(e => new[] { e.Late, e.Early }).Distinct(StringComparer.Ordinal))
            if (!index.ContainsKey(id)) Visit(id);
        return cycles;
    }

    static NeedProblem OrderProblem(Edge edge, IReadOnlyList<ModManifest> topFirst, Dictionary<string, ModManifest> byId, List<Edge> edges, List<List<string>> cycles)
    {
        var (late, early) = (byId[edge.Late], byId[edge.Early]);
        var moved = byId[edge.Declared];
        var other = moved == late ? early : late;
        var need = $"{late.Name} must load after {early.Name}, so it sits above it on the Mods page";
        if (Group(late) != Group(early))
            return new(moved.Id, NeedKind.Order, [other.Id], need + ", but they are in different groups, which keep their places. Tell the mod's author.");
        return new(moved.Id, NeedKind.Order, [other.Id], need + $". Move {moved.Name} {(moved == late ? "above" : "below")} {other.Name}.",
            FixOrder(topFirst, moved, edge, edges.Where(e => !cycles.Any(c => c.Contains(e.Late) && c.Contains(e.Early))).ToList(), byId));
    }

    // The page's groups, top first, whose order the page keeps: shared gameplay, per-player gameplay, client only.
    static int Group(ModManifest mod) => mod.Cosmetic ? 2 : ModCatalog.Tier(mod) == CoopTier.PerPlayer ? 1 : 0;

    // The order with the moved mod at the place nearest its own that meets all of its needs within its group; when
    // none does, just past the other mod of this one need.
    static List<string> FixOrder(IReadOnlyList<ModManifest> topFirst, ModManifest moved, Edge edge, List<Edge> edges, Dictionary<string, ModManifest> byId)
    {
        var ids = topFirst.Select(m => m.Id).ToList();
        var from = ids.IndexOf(moved.Id);
        ids.RemoveAt(from);
        bool Same(string id) => Group(byId[id]) == Group(moved);
        var below = edges.Where(e => e.Late == moved.Id && Same(e.Early)).Select(e => ids.IndexOf(e.Early)).ToList();
        var above = edges.Where(e => e.Early == moved.Id && Same(e.Late)).Select(e => ids.IndexOf(e.Late)).ToList();
        var (lowest, highest) = (above.Count > 0 ? above.Max() + 1 : 0, below.Count > 0 ? below.Min() : ids.Count);
        var at = lowest <= highest ? Math.Clamp(from, lowest, highest)
            : edge.Late == moved.Id ? ids.IndexOf(edge.Early) : ids.IndexOf(edge.Late) + 1;
        ids.Insert(at, moved.Id);
        return ids;
    }
}
