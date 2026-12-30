using System.Text.Json;
using System.Text.Json.Nodes;

namespace HellForge.Core;

// A small file of the player's settings (mission-rewards.json, mission-pickups.json): an object that holds only changes, with
// "custom" for whether the player's own values are the ones in use. What cannot be read is reported and left at its default.
static class SettingsFile
{
    public const int MaxBytes = 64 * 1024;
    public const string CustomKey = "custom";

    public static T Load<T>(string? path, string name, Func<string, T> parse, Action<string>? problem) where T : new()
    {
        if (path == null || !File.Exists(path)) return new();
        try
        {
            if (new FileInfo(path).Length > MaxBytes) { problem?.Invoke($"{name} is over {MaxBytes / 1024} KB; the defaults are used."); return new(); }
            return parse(File.ReadAllText(path));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { problem?.Invoke($"{name} not read ({error.Message}); the defaults are used."); return new(); }
    }

    // A repeated key is an ArgumentException and half a character (an unpaired surrogate) an InvalidOperationException, and they
    // surface only when the object is read, so the reading is in the try too.
    public static T Parse<T>(string json, string name, Func<JsonObject, bool, T> read, Action<string>? problem) where T : new()
    {
        try
        {
            if (JsonNode.Parse(json) is JsonObject top) return read(top, Custom(top, name, problem));
            problem?.Invoke($"{name} is not an object of settings; the defaults are used.");
        }
        catch (Exception error) when (error is JsonException or ArgumentException or InvalidOperationException) { problem?.Invoke($"{name} is not valid JSON ({error.Message}); the defaults are used."); }
        return new();
    }

    static bool Custom(JsonObject top, string name, Action<string>? problem)
    {
        if (top[CustomKey] is not { } custom) return false;
        if (custom is JsonValue value && value.TryGetValue<bool>(out var on)) return on;
        problem?.Invoke($"{name}: \"{CustomKey}\" is not true or false; false is used.");
        return false;
    }

    public static string ToJson(bool custom, Action<JsonObject> values)
    {
        var top = new JsonObject();
        if (custom) top[CustomKey] = true;
        values(top);
        return top.ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n";
    }

    // Through a temporary file, so a session that starts meanwhile never reads half of one. No changes, no file.
    public static void Save(string path, bool isDefault, string json)
    {
        if (isDefault) { if (File.Exists(path)) File.Delete(path); return; }
        var temporary = path + ".tmp";
        File.WriteAllText(temporary, json);
        File.Move(temporary, path, overwrite: true);
    }
}
