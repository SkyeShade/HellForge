using System.Globalization;
using HellForge.Core;

namespace HellForge.LocalBackend;

// A log in the session's evidence folder that is written while a reward is paid. A line that cannot be written (the file is
// locked, say) is dropped, so it never stops the reward: the profile has it by then, and a request sent again pays nothing.
// The next line that is written says how many were dropped and why.
public sealed class EvidenceLog(string path)
{
    readonly object gate = new();
    int dropped;
    string reason = "";

    public void Write(string message)
    {
        lock (gate)
        {
            var text = dropped == 0 ? Line(message) : Line($"{dropped} line(s) before this could not be written: {reason}") + Line(message);
            try
            {
                File.AppendAllText(path, text);
                dropped = 0;
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException)
            {
                dropped++;
                reason = Privacy.Scrub(error.Message);
            }
        }
    }

    static string Line(string message) => DateTime.UtcNow.ToString("HH:mm:ss.fff", CultureInfo.InvariantCulture) + " " + message + Environment.NewLine;
}
