using System.Text.Json;
using HellForge.Core;

namespace HellForge.Launcher;

// result.json is written whole and moved into place, and it embeds every backend request, so it can be large. Keeps the
// last parsed state and parses again only when the file's size or last-write time changed. Once the runner is not
// running the run is over: even a result without completedUtc cannot change, and the launcher shows that it ended.
sealed class ResultFile
{
    readonly Func<string, JsonElement?> read;
    JsonElement? state;
    long length = -1;
    DateTime writeTimeUtc;
    bool finished;

    public ResultFile(Func<string, JsonElement?>? read = null) => this.read = read ?? SessionFiles.ReadJson;

    public bool Finished => finished;

    public void Reset()
    {
        state = null;
        length = -1;
        writeTimeUtc = default;
        finished = false;
    }

    // The current state, or null when there is none or the run has finished. A state is final once the runner is not
    // running, whether or not its cleanup managed to write completedUtc.
    public JsonElement? Read(string path, bool runnerRunning)
    {
        if (finished) return null;
        var current = ReadChanged(path);
        if (current is { ValueKind: JsonValueKind.Object } && !runnerRunning) finished = true;
        return current;
    }

    internal sealed record LuaSkip(string Name, string Reason);

    // A missing list means staging hasn't reported yet, or the session used an older runner.
    internal static Dictionary<string, LuaSkip>? ReadLuaSkips(JsonElement result)
    {
        if (result.ValueKind != JsonValueKind.Object || !result.TryGetProperty("mods", out var mods) ||
            mods.ValueKind != JsonValueKind.Object || !mods.TryGetProperty("compatibilitySkips", out var skips) ||
            skips.ValueKind != JsonValueKind.Array) return null;
        var found = new Dictionary<string, LuaSkip>(StringComparer.Ordinal);
        foreach (var skip in skips.EnumerateArray())
        {
            if (skip.ValueKind != JsonValueKind.Object) continue;
            if (StringField(skip, "id") is { } id && StringField(skip, "name") is { } name &&
                StringField(skip, "reason") is { } reason) found.TryAdd(id, new(name, reason));
        }
        return found;
    }

    static string? StringField(JsonElement record, string key) =>
        record.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.String &&
        value.GetString() is { } text && !string.IsNullOrWhiteSpace(text) ? text : null;

    JsonElement? ReadChanged(string path)
    {
        long fileLength;
        DateTime fileWriteTimeUtc;
        try
        {
            var file = new FileInfo(path);
            if (!file.Exists) return null;
            fileLength = file.Length;
            fileWriteTimeUtc = file.LastWriteTimeUtc;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return null; }
        if (state is { } cached && fileLength == length && fileWriteTimeUtc == writeTimeUtc) return cached;
        if (read(path) is not { } parsed) return null;
        state = parsed;
        length = fileLength;
        writeTimeUtc = fileWriteTimeUtc;
        return parsed;
    }
}
