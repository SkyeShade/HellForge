namespace HellForge.LocalBackend;

// Keep this separate from optional identity evidence: routine Sandbox diagnosis does not need IDs or payloads.
internal sealed class MissionDecisionTrace(string directory, bool observeOnly = false)
{
    readonly object gate = new();
    bool unavailable;
    int recordsLeft = 512;
    const int MaxRepeatedDecisions = 32;
    readonly HashSet<string> reasons = new(StringComparer.Ordinal);

    internal readonly record struct Xp(string Reason, int Difficulty, int Succeeded, int? Primary, uint? Configured,
        long Stock, long Operation, long Reply);

    public void Reward(Xp xp, MissionObjectiveReport.ReportCounts report)
    {
        var detail = FormattableString.Invariant(
            $"scope=reported_entries_only distinctSucceeded={report.DistinctSucceeded} reportPrimary={report.Primary} reportNonPrimary={report.Other} reportUnclassified={report.Unclassified} duplicates={report.Duplicate} unknown={report.Unknown} malformed={report.Malformed} roleScope={report.RoleScope} typeRolesSucceededOverReports={report.TypeRoles} omittedTypes={report.OmittedTypes}");
        if (observeOnly)
            Write(FormattableString.Invariant($"objective-report non-sandbox-local succeeded={xp.Succeeded} {detail}"));
        else
            Write(FormattableString.Invariant(
                $"reward {xp.Reason} difficulty={xp.Difficulty} succeeded={xp.Succeeded} primary={xp.Primary} configured={xp.Configured} primaryAppliedOnce={xp.Reason == "primary-applied"} {detail} stock={xp.Stock} operation={xp.Operation} reply={xp.Reply}"));
    }

    public void Selection(string reason, MissionSelection.LobbyBinding before, MissionSelection.LobbyBinding after,
        long? state = null, string? detail = null)
    {
        var start = reason.StartsWith("start-", StringComparison.Ordinal);
        if (start || reason == "clear") reasons.Clear();
        var stateLabel = state is 1 or 2 or 3 or 5 ? FormattableString.Invariant($"{state}") : state.HasValue ? "other" : "";
        var summary = FormattableString.Invariant($"selection {reason} before={before} after={after} state={stateLabel}");
        if (detail != null) summary += " detail=" + detail;
        if (before != after || start || reason == "clear" ||
            reason == "Changed" && before == MissionSelection.LobbyBinding.Candidate ||
            detail != null && reasons.Count < MaxRepeatedDecisions && reasons.Add(summary))
            Write(summary);
    }

    public void Timer(string action, bool? written)
    {
        var status = written switch { true => "written", false => "write-failed", _ => "unavailable" };
        Write($"timer {action} {status}");
    }

    public void ReceiptConflict()
    {
        if (!observeOnly) Write("reward receipt-conflict");
    }

    void Write(string message)
    {
        lock (gate)
        {
            if (unavailable || recordsLeft <= 0) return;
            recordsLeft--;
            try
            {
                File.AppendAllText(Path.Combine(directory, "mission-decisions.log"),
                    FormattableString.Invariant($"{DateTimeOffset.UtcNow:O} {message}\n"));
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { unavailable = true; }
        }
    }
}
