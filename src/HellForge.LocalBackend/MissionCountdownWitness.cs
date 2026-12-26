using System.Diagnostics;
using System.Text.Json.Nodes;

namespace HellForge.LocalBackend;

// Observes the accepted local selection pipeline. Both phases are provisional; neither proves the native launch or
// authorizes changing the HiveMind countdown.
sealed class MissionCountdownWitness(string directory, string? valuesPath, string? changesPath)
{
    internal const string FileName = "mission-countdown-witness.json";
    internal readonly record struct Identity(long OperationId, long OperationSeed, string Seed, uint Definition, uint Title, int Faction, int Difficulty);
    readonly record struct Snapshot(Guid Window, Identity Identity, float? Seconds, int? Slot, string? MissionId);
    Snapshot? prior;
    bool initialized;

    internal static MissionCountdownWitness? TryCreate(BackendSettings settings)
    {
        if (settings.SandboxStatsDirectory is not { } directory ||
            !settings.ObserveCountdown && Environment.GetEnvironmentVariable("HF_SANDBOX_MISSION_IDENTITY_EVIDENCE") != "1") return null;
        var witness = new MissionCountdownWitness(directory, settings.MissionStatsPath, settings.MissionStatsChangesPath);
        return witness.Publish(null) ? witness : null;
    }

    internal void Stage(Identity identity)
    {
        if (!MissionCountdownStaging.SupportsDifficulty(identity.Difficulty))
        {
            Clear();
            return;
        }
        var window = prior is { Slot: null } previous && previous.Identity == identity ? previous.Window : Guid.NewGuid();
        _ = Publish(new(window, identity, Preference(identity), null, null));
    }

    internal void Started(Identity identity, int slot, string missionId)
    {
        if (prior is { Slot: null } staged && staged.Identity == identity)
            _ = Publish(staged with { Seconds = Preference(identity), Slot = slot, MissionId = missionId });
        else Clear();
    }

    float? Preference(Identity identity) =>
        MissionCountdownStaging.ReadLimit(valuesPath, changesPath, identity.Faction, identity.Title, identity.Difficulty);

    internal void Clear() => Publish(null);

    bool Publish(Snapshot? snapshot)
    {
        if (initialized && prior == snapshot) return true;
        var row = new JsonObject { ["version"] = 1, ["phase"] = "closed", ["timestamp"] = Stopwatch.GetTimestamp() };
        if (snapshot is { } active)
        {
            row["phase"] = active.Slot.HasValue ? "start-observed" : "selection";
            row["window"] = active.Window.ToString("N");
            row["operationId"] = active.Identity.OperationId;
            row["operationSeed"] = active.Identity.OperationSeed;
            row["seed"] = active.Identity.Seed;
            row["definitionId"] = active.Identity.Definition;
            row["titleId"] = active.Identity.Title;
            row["race"] = active.Identity.Faction;
            row["difficulty"] = active.Identity.Difficulty;
            row["seconds"] = active.Seconds;
            if (active.Slot is int slot) row["missionIndex"] = slot;
            if (active.MissionId is { } id) row["missionId"] = id;
        }
        if (!Write(row))
        {
            Console.Error.WriteLine("Sandbox countdown witness: could not publish the local observation.");
            return false;
        }
        prior = snapshot;
        initialized = true;
        return true;
    }

    bool Write(JsonObject row)
    {
        try
        {
            if ((Directory.CreateDirectory(directory).Attributes & FileAttributes.ReparsePoint) != 0) return false;
            var path = Path.Combine(directory, FileName);
            var staging = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                using (var file = new FileStream(staging, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                using (var writer = new StreamWriter(file))
                    writer.Write(row.ToJsonString());
                File.Move(staging, path, overwrite: true);
                return true;
            }
            finally { if (File.Exists(staging)) File.Delete(staging); }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return false; }
    }
}
