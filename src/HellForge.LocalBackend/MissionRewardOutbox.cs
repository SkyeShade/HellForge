using System.Text.Json;
using System.Text.Json.Nodes;

namespace HellForge.LocalBackend;

// A host's payout and its outstanding deliveries belong to the same profile commit.
// The longer receipt covers delayed retries after paidMissions rolls over.
internal static class MissionRewardOutbox
{
    internal const string Pending = "coopRewardOutboxV1", Receipts = "coopRewardReceiptsV1";
    internal sealed record Delivery(ulong Host, ulong Guest, MissionRewardRelay.Result Result, DateTime Until, string? RecipientProfileId = null)
    {
        internal string Key() => KeyFor(Host, Guest, Result.Mission);
    }

    static string KeyFor(ulong host, ulong guest, string mission) => $"{host:X}/{guest:X}/{mission}";

    internal static bool Recorded(JsonObject progress, string mission) =>
        progress[Receipts] is JsonObject seen && seen[mission] is JsonValue value &&
        value.TryGetValue<long>(out var until) && until > DateTime.UtcNow.Ticks;

    internal static void Record(JsonObject progress, string mission, ulong? recipient = null)
    {
        var seen = progress[Receipts] as JsonObject;
        if (seen == null) progress[Receipts] = seen = new JsonObject();
        var now = DateTime.UtcNow;
        foreach (var (key, value) in seen.ToArray())
            if (value is JsonValue v && v.TryGetValue<long>(out var expiry) && expiry <= now.Ticks) seen.Remove(key);
        var until = now.AddDays(60).Ticks;
        seen[mission] = until;
        if (recipient is ulong account) seen[$"{mission}/{account:X}"] = until;
    }

    // Serialize the sibling check and the profile commit across backend processes.
    internal static FileStream? LockProfiles(ProfileStore store, out DirectoryInfo? profiles)
    {
        profiles = null;
        if (store.FilePath == null || new FileInfo(store.FilePath).Directory?.Parent is not { } root ||
            !root.Name.Equals("profiles", StringComparison.OrdinalIgnoreCase)) return null;
        profiles = root;
        return new FileStream(Path.Combine(root.FullName, ".coop-reward.lock"), FileMode.OpenOrCreate,
            FileAccess.ReadWrite, FileShare.None);
    }

    // true means already credited, false means unknown owner (retry without ACK), null means no match.
    internal static bool? OtherReceipt(DirectoryInfo profiles, string current, string mission, ulong recipient)
    {
        bool ambiguous = false;
        foreach (var folder in profiles.EnumerateDirectories())
        {
            var path = Path.Combine(folder.FullName, ProfileStore.FileName);
            if (path == current) continue;
            var saved = ReadSibling(folder, path);
            if (saved?["progression"] is not JsonObject progress || !Recorded(progress, mission)) continue;
            if (Recorded(progress, $"{mission}/{recipient:X}")) return true;
            if (!progress[Receipts]!.AsObject().Any(pair => pair.Key.StartsWith(mission + "/", StringComparison.Ordinal)))
                ambiguous = true;
        }
        return ambiguous ? false : null;
    }

    static JsonObject? ReadSibling(DirectoryInfo folder, string path)
    {
        if ((folder.Attributes & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Cannot verify linked profile.");
        try
        {
            if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Cannot verify linked profile data.");
            return ProfileStore.Load(path);
        }
        catch (FileNotFoundException) { return null; }
    }

    internal static void Enqueue(JsonObject progress, Delivery[] deliveries)
    {
        if (deliveries.Length == 0) return;
        var queue = progress[Pending] as JsonObject;
        if (queue == null) progress[Pending] = queue = new JsonObject();
        foreach (var item in deliveries)
            queue[item.Key()] = JsonSerializer.SerializeToNode(item, BackendJson.Default.Delivery);
        Record(progress, deliveries[0].Result.Mission);
    }

    internal static IEnumerable<Delivery> Read(JsonObject queue, ulong host)
    {
        foreach (var (key, node) in queue)
        {
            Delivery? item;
            try { item = node.Deserialize(BackendJson.Default.Delivery); }
            catch (JsonException) { continue; }
            if (item?.Host == host && item.Guest != 0 && item.Guest != host && item.Result is { Valid: true } &&
                item.Key() == key) yield return item;
        }
    }

    internal static bool Remove(ProfileStore store, ulong host, ulong guest, string mission)
    {
        var key = KeyFor(host, guest, mission);
        if (!store.HasPendingReward(key)) return false;
        return store.TryChange((progress, _) =>
        {
            if (progress[Pending] is not JsonObject queue || !queue.Remove(key)) return false;
            if (queue.Count == 0) progress.Remove(Pending);
            return true;
        });
    }
}
