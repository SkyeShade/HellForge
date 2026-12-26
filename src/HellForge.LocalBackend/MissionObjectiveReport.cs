using System.Text.Json;

namespace HellForge.LocalBackend;

// This does not assign roles. The provider must attest each ID for this exact confirmed selection.
internal static class MissionObjectiveReport
{
    internal readonly record struct Scope(uint Definition, uint Title, int Faction, int Difficulty);

    internal static int? CountSucceededPrimary(Scope scope, IEnumerable<JsonElement> lists, Func<Scope, uint, bool?> classify)
    {
        var seen = new HashSet<uint>();
        var count = 0;
        var found = false;
        foreach (var list in lists)
        {
            if (list.ValueKind != JsonValueKind.Array) return null;
            found = true;
            foreach (var objective in list.EnumerateArray())
            {
                if (!TryRead(objective, out uint id, out var succeeded) || !seen.Add(id) ||
                    classify(scope, id) is not bool primary) return null;
                if (succeeded && primary) count++;
            }
        }
        return found ? count : null;
    }

    internal readonly record struct SideExperience(int Count, long Amount);

    internal static SideExperience ConfiguredSideExperience(JsonElement report, JsonElement settings, Func<uint, int?> classify, string prefix = "")
    {
        if (settings.ValueKind != JsonValueKind.Object || report.ValueKind != JsonValueKind.Object ||
            !report.TryGetProperty("objectives", out var objectives) ||
            objectives.ValueKind != JsonValueKind.Array) return default;
        var seen = new HashSet<uint>();
        var count = 0;
        var amount = 0L;
        foreach (var objective in objectives.EnumerateArray())
        {
            // A repeated type cannot be separated into instances in the end report.
            if (!TryRead(objective, out var id, out var succeeded) || !seen.Add(id)) return default;
            if (!succeeded || classify(id) is not (2 or 3) ||
                MissionRewardRules.Number(settings, prefix + id.ToString(System.Globalization.CultureInfo.InvariantCulture)) is not uint value) continue;
            count++;
            amount += value;
        }
        return new(count, amount);
    }

    // Counts report rows, not in-game steps. A client may combine multiple steps into one reported type.
    internal readonly record struct ReportCounts(int DistinctSucceeded, int Primary, int Other, int Unclassified,
        int Duplicate, int Unknown, int Malformed, bool RoleScope, string TypeRoles, int OmittedTypes);

    internal static ReportCounts Describe(IEnumerable<JsonElement> lists, Func<uint, bool?>? classify)
    {
        var census = new ReportCensus(classify);
        foreach (var list in lists)
        {
            if (list.ValueKind == JsonValueKind.Array)
                foreach (var entry in list.EnumerateArray()) census.Visit(entry);
            else census.Malformed++;
        }
        return census.Counts();
    }

    sealed class ReportCensus(Func<uint, bool?>? classify)
    {
        const int MaxLoggedTypes = 8;
        readonly HashSet<uint> seen = [];
        readonly HashSet<uint> succeededTypes = [];
        readonly Dictionary<uint, (bool Primary, int Succeeded, int Reports)> loggedTypes = [];
        int primary, other, unclassified, duplicate, unknown, omitted;
        public int Malformed;

        internal void Visit(JsonElement entry)
        {
            if (!TryRead(entry, out uint id, out var succeeded))
            {
                Malformed++;
                if (HasSucceeded(entry)) unclassified++;
                return;
            }
            var first = seen.Add(id);
            if (!first) duplicate++;
            var role = classify?.Invoke(id);
            if (role is bool known) NoteType(id, known, succeeded, first);
            else if (classify != null) unknown++;
            if (!succeeded) return;
            succeededTypes.Add(id);
            if (role == true) primary++;
            else if (role == false) other++;
            else unclassified++;
        }

        void NoteType(uint id, bool isPrimary, bool succeeded, bool first)
        {
            if (loggedTypes.TryGetValue(id, out var prior))
                loggedTypes[id] = (isPrimary, prior.Succeeded + (succeeded ? 1 : 0), prior.Reports + 1);
            else if (loggedTypes.Count < MaxLoggedTypes)
                loggedTypes.Add(id, (isPrimary, succeeded ? 1 : 0, 1));
            else if (first) omitted++;
        }

        internal ReportCounts Counts()
        {
            // Only types resolved by the deployed mission's stock catalogue may be written, never unrecognized input IDs.
            var labels = loggedTypes.Select(entry => FormattableString.Invariant(
                $"{entry.Key}:{(entry.Value.Primary ? "primary" : "non-primary")}:{entry.Value.Succeeded}/{entry.Value.Reports}"));
            return new(succeededTypes.Count, primary, other, unclassified, duplicate, unknown, Malformed, classify != null,
                loggedTypes.Count == 0 ? "none" : string.Join(',', labels), omitted);
        }
    }

    static bool HasSucceeded(JsonElement entry) => entry.ValueKind == JsonValueKind.Object &&
        entry.TryGetProperty("succeeded", out var value) && value.ValueKind == JsonValueKind.True;

    static bool TryRead(JsonElement objective, out uint id, out bool succeeded)
    {
        id = 0;
        succeeded = false;
        if (objective.ValueKind != JsonValueKind.Object ||
            !objective.TryGetProperty("id", out var key) || key.ValueKind != JsonValueKind.Number ||
            !key.TryGetUInt32(out id) || id == 0 || !objective.TryGetProperty("succeeded", out var success) ||
            success.ValueKind is not (JsonValueKind.True or JsonValueKind.False)) return false;
        succeeded = success.GetBoolean();
        return true;
    }
}
