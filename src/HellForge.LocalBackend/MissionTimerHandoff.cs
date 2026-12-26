using System.Globalization;
using System.Text;

namespace HellForge.LocalBackend;

internal sealed class MissionTimerHandoff(string sandboxStatsDirectory)
{
    internal const string Name = "mission-timer-deployment.txt";
    const string Closed = "2:closed";

    internal bool Set(long operation, int slot, int faction, int difficulty, uint title, string missionId) =>
        operation >= 0 && slot is >= 0 and < 16 && faction is >= 2 and <= 4 && difficulty is >= 1 and <= 11 && title != 0 && Guid.TryParse(missionId, out var deployment) && deployment != Guid.Empty &&
        Write(string.Create(CultureInfo.InvariantCulture, $"2:active:{operation}:{slot}:{faction}:{difficulty}:{title}:{deployment:N}"));

    internal bool Clear() => Write(Closed);

    bool Write(string receipt) => WriteReceipt(sandboxStatsDirectory, Name, Encoding.ASCII.GetBytes(receipt));

    internal static bool WriteReceipt(string directory, string name, ReadOnlySpan<byte> payload)
    {
        // The receipt belongs to this launcher run in either mode and is not copied to saved preferences.
        // Replace atomically so a reader sees a complete deployment record or a complete tombstone.
        try
        {
            if ((File.GetAttributes(directory) & FileAttributes.ReparsePoint) != 0) return false;
            var path = Path.Combine(directory, name);
            var temp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                using (var stream = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                    stream.Write(payload);
                File.Move(temp, path, overwrite: true);
                return true;
            }
            finally { if (File.Exists(temp)) File.Delete(temp); }
        }
        catch (IOException) { return false; }
        catch (UnauthorizedAccessException) { return false; }
    }
}
