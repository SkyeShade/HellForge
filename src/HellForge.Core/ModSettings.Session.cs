namespace HellForge.Core;

// Mods page switches a session reads when it starts.
public static partial class ModSettings
{
    // Multiplayer: the player's explicit choice for strangers, or null when they never chose (the sandbox decides then).
    public static void SetPlayWithStrangers(string modsFolder, bool? allow) => Change(modsFolder, state => state.PlayWithStrangers = allow);
    public static bool? PlayWithStrangers(string modsFolder) => Read(modsFolder).PlayWithStrangers;
    // Whether strangers may reach this machine now: the player's choice if they made one, else whether the game is
    // sandboxed (the task's default: a sandboxed game takes strangers, an unsandboxed one does not).
    public static bool StrangersEffective(bool? chosen, bool sandboxed) => chosen ?? sandboxed;
    // The first session with strangers on by default showed the warning; later ones do not.
    public static void SetStrangersWarned(string modsFolder) => Change(modsFolder, state => state.StrangersWarned = true);

    // Experimental: whether the next session's mods may change while the game runs, on the Mods page and with a host's
    // mods (APPLY AND JOIN). Read when a session starts.
    public static void SetLiveChanges(string modsFolder, bool live) => Change(modsFolder, state => state.LiveChanges = live);
    public static bool LiveChanges(string modsFolder) => Read(modsFolder).LiveChanges;

    public static void SetSkipIncompatibleLua(string modsFolder, bool skip) => Change(modsFolder, state => state.SkipIncompatibleLua = skip);
    public static bool SkipIncompatibleLua(string modsFolder) => Read(modsFolder).SkipIncompatibleLua;
}
