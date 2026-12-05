using System.Buffers.Binary;

namespace HellForge.Core;

internal static class LuaBytecode
{
    internal const int MaxReadBytes = 128;
    internal enum Family { Lua51, LuaJit }
    internal sealed record Header(Family Runtime, byte Version, uint Flags, ulong Lua51Abi);
    internal sealed record TargetProfile(Family Runtime, byte? Version = null, bool? Fr2 = null, bool? Ffi = null, ulong? Lua51Abi = null);

    const string LuaJitBuild = "25480438";
    const string LuaJitExe = "F5FEE03DCFDB2E553A4752C283590950AC13316B376D8196AA556FF0400D5F06";

    // Pin to the launched executable, not the installed Steam app. The published build comparison establishes the
    // LuaJIT family; it does not establish all the loader's ABI settings. See BingusSharedLoader's build comparison.
    internal static TargetProfile? TargetForBuild(string buildId, string? verifiedExeSha256) =>
        buildId == LuaJitBuild && string.Equals(verifiedExeSha256, LuaJitExe, StringComparison.OrdinalIgnoreCase)
            ? new(Family.LuaJit) : null;

    // Only a prefix of the exact version-2 Lua resource is needed. Never search for signatures inside the file:
    // a script can quote them and unrelated resource data can contain the same bytes.
    internal static Header? Inspect(ReadOnlySpan<byte> wrappedPrefix, long resourceSize)
    {
        if (wrappedPrefix.Length is < 8 or > MaxReadBytes || resourceSize < wrappedPrefix.Length ||
            BinaryPrimitives.ReadUInt32LittleEndian(wrappedPrefix[4..]) != 2 ||
            BinaryPrimitives.ReadUInt32LittleEndian(wrappedPrefix) != resourceSize - 8) return null;
        var data = wrappedPrefix[8..];
        var size = resourceSize - 8;
        return data.StartsWith("\u001bLua"u8) ? InspectLua51(data, size) : InspectLuaJit(data, size);
    }

    static Header? InspectLua51(ReadOnlySpan<byte> data, long size)
    {
        if (data.Length < 12 || data[4] != 0x51 || data[5] != 0 || data[6] > 1 || data[11] > 1 ||
            !AbiWidth(data[7]) || !AbiWidth(data[8]) || !AbiWidth(data[9]) || !AbiWidth(data[10]) ||
            size < 12 + data[8] + 2 * data[7] + 4) return null;
        return new(Family.Lua51, 0x51, 0, BinaryPrimitives.ReadUInt64LittleEndian(data[4..12]));
    }

    static Header? InspectLuaJit(ReadOnlySpan<byte> data, long size)
    {
        if (!data.StartsWith("\u001bLJ"u8) || data.Length < 6 || data[3] is not (1 or 2)) return null;
        var cursor = 4;
        if (!ReadUleb(data, ref cursor, out var flags) ||
            (flags & ~(data[3] == 1 ? 0x07U : 0x1fU)) != 0) return null;
        if ((flags & 2) == 0)
        {
            if (!ReadUleb(data, ref cursor, out var name) || name > data.Length - cursor) return null;
            cursor += (int)name;
        }
        if (!ReadUleb(data, ref cursor, out var proto) || proto < 7 || proto >= size - cursor) return null;
        return new(Family.LuaJit, data[3], flags, 0);
    }

    static bool AbiWidth(byte value) => value is 2 or 4 or 8;

    static bool ReadUleb(ReadOnlySpan<byte> bytes, ref int cursor, out uint result)
    {
        result = 0;
        for (var shift = 0; shift <= 28 && cursor < bytes.Length; shift += 7)
        {
            var value = bytes[cursor++];
            if (shift == 28 && value > 15) return false;
            result |= (uint)(value & 127) << shift;
            if (value < 128) return shift == 0 || value != 0;
        }
        return false;
    }

    // A matching header cannot prove the module will run. Unknowns go through the usual launch path.
    internal static string? Mismatch(Header? header, TargetProfile? target)
    {
        if (header == null || target == null) return null;
        if (header.Runtime != target.Runtime)
            return $"Compiled for {Name(header.Runtime)}, but the game uses {Name(target.Runtime)}.";
        if (header.Runtime == Family.Lua51)
            return target.Lua51Abi is { } abi && header.Lua51Abi != abi ? "Lua 5.1 bytecode ABI does not match the game." : null;
        if (target.Version is { } version && header.Version != version)
            return "LuaJIT bytecode version does not match the game.";
        if (header.Version == 2 && target.Fr2 is { } fr2 && ((header.Flags & 8) != 0) != fr2)
            return "LuaJIT bytecode frame layout does not match the game.";
        return target.Ffi == false && (header.Flags & 4) != 0 ? "LuaJIT bytecode requires FFI, which the game does not provide." : null;
    }

    static string Name(Family family) => family == Family.LuaJit ? "LuaJIT" : "Lua 5.1";
}
