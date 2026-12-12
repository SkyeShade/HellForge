using System.Buffers.Binary;
using HellForge.Core;
using HellForge.Core.GameData;

static class LuaBytecodeTests
{
    static byte[] Resource(byte[] data)
    {
        var resource = new byte[8 + data.Length];
        BinaryPrimitives.WriteUInt32LittleEndian(resource, (uint)data.Length);
        BinaryPrimitives.WriteUInt32LittleEndian(resource.AsSpan(4), 2);
        data.CopyTo(resource, 8);
        return resource;
    }

    static LuaBytecode.Header? Inspect(byte[] data)
    {
        var resource = Resource(data);
        return LuaBytecode.Inspect(resource, resource.Length);
    }

    public static void Register(Action<string, Action> test, Action<bool, string> check, string root)
    {
        // Synthetic headers describe the ABI without storing or running a compiled program.
        byte[] lua51 = [0x1b, 0x4c, 0x75, 0x61, 0x51, 0, 1, 4, 4, 4, 8, 0, .. new byte[32]];
        byte[] jit = [0x1b, 0x4c, 0x4a, 2, 2, 7, .. new byte[8]];
        test("Lua bytecode: only the exact launched build pin gets a production target", () =>
        {
            var pinned = SupportedBuild.Current;
            const string build = "25480438";
            const string exe = "F5FEE03DCFDB2E553A4752C283590950AC13316B376D8196AA556FF0400D5F06";
            var target = LuaBytecode.TargetForBuild(build, exe);
            check(target?.Runtime == LuaBytecode.Family.LuaJit, "The exact LuaJIT build and executable hash did not match.");
            check(pinned.BuildId != build || LuaBytecode.TargetForBuild(pinned.BuildId, pinned.ExeSha256) is not null,
                "The project pin for the known build did not match its Lua target.");
            check(LuaBytecode.TargetForBuild(build, null) is null &&
                LuaBytecode.TargetForBuild(build, new string('0', 64)) is null &&
                LuaBytecode.TargetForBuild("25988413", exe) is null &&
                LuaBytecode.TargetForBuild("future", exe) is null,
                "A missing hash, different build, or unsupported Steam install got a target.");
            check(LuaBytecode.Mismatch(Inspect(lua51), target)?.Contains("LuaJIT", StringComparison.Ordinal) == true,
                "The exact build did not flag the other bytecode family.");
            var fr2 = jit.ToArray();
            fr2[4] |= 8;
            check(LuaBytecode.Mismatch(Inspect(fr2), target) == null, "The production target assumed unstated frame flags.");
        });

        test("Lua bytecode: synthetic profiles distinguish family, version, layout and optional FFI", () =>
        {
            var stock = new LuaBytecode.TargetProfile(LuaBytecode.Family.Lua51, Lua51Abi: Inspect(lua51)?.Lua51Abi);
            var lj = new LuaBytecode.TargetProfile(LuaBytecode.Family.LuaJit, Version: 2, Fr2: false, Ffi: false);
            check(LuaBytecode.Mismatch(Inspect(jit), stock)?.Contains("Lua 5.1", StringComparison.Ordinal) == true &&
                LuaBytecode.Mismatch(Inspect(lua51), lj)?.Contains("LuaJIT", StringComparison.Ordinal) == true,
                "The synthetic profiles did not flag cross-family inputs in both directions.");
            var abi = lua51.ToArray();
            abi[8] = 8;
            var frame = jit.ToArray();
            frame[4] |= 8;
            var ffi = jit.ToArray();
            ffi[4] |= 4;
            var version = jit.ToArray();
            version[3] = 1;
            check(LuaBytecode.Mismatch(Inspect(abi), stock)?.Contains("ABI", StringComparison.Ordinal) == true &&
                LuaBytecode.Mismatch(Inspect(frame), lj)?.Contains("frame", StringComparison.Ordinal) == true &&
                LuaBytecode.Mismatch(Inspect(ffi), lj)?.Contains("FFI", StringComparison.Ordinal) == true &&
                LuaBytecode.Mismatch(Inspect(version), lj)?.Contains("version", StringComparison.Ordinal) == true,
                "A declared ABI mismatch was not identified.");
            check(LuaBytecode.Mismatch(Inspect(lua51), stock) == null && LuaBytecode.Mismatch(Inspect(jit), lj) == null,
                "A matching header yielded an incompatibility notice.");
        });

        test("Lua bytecode: the exact resource bounds and header determine whether evidence exists", () =>
        {
            var good = Resource(jit);
            var wrongVersion = good.ToArray();
            wrongVersion[4] = 3;
            byte[] source = "-- Author source\nreturn 1\n"u8.ToArray();
            byte[] leading = [0, .. jit];
            byte[] custom = [0x1b, 0x4c, 0x4a, 0x82, .. jit[4..]];
            byte[] badUleb = [0x1b, 0x4c, 0x4a, 2, 0x80, 0x80, 0x80, 0x80, 0x80, 1];
            check(Inspect(source) == null && Inspect(leading) == null && Inspect(custom) == null &&
                Inspect(badUleb) == null && Inspect(jit[..5]) == null && Inspect(lua51[..12]) == null,
                "Source, unrelated, unrecognized, or truncated data provided evidence of a mismatch.");
            check(LuaBytecode.Inspect(wrongVersion, good.Length) == null &&
                LuaBytecode.Inspect(good, good.Length + 1) == null &&
                LuaBytecode.Inspect(good, good.Length - 1) == null,
                "An unknown wrapper or inconsistent length provided evidence of a mismatch.");
            byte[] longModule = [.. jit, .. new byte[LuaBytecode.MaxReadBytes]];
            var bounded = Resource(longModule);
            check(LuaBytecode.Inspect(bounded.AsSpan(0, LuaBytecode.MaxReadBytes), bounded.Length) != null &&
                LuaBytecode.Inspect(bounded, bounded.Length) == null,
                "Prefix inspection did not honor the read bound.");
        });
        test("Lua bytecode: only a declared, required, lone compiled chunk can skip a mod", () =>
        {
            const string patch = "9ba626afa44a3aa3.patch_0";
            var key = new ResourceKey(ResourceTypes.Lua, ResourceTypes.Hash("mods/test/probe"));
            ModManifest Fixture(string id, byte[] body, bool mixed = false)
            {
                var folder = Path.Combine(root, id);
                var data = Directory.CreateDirectory(Path.Combine(folder, "data")).FullName;
                File.WriteAllText(Path.Combine(folder, "hellforge-lua.json"),
                    """{"format":1,"requiredChunk":"mods/test/probe"}""");
                var resources = new Dictionary<ResourceKey, ResourceParts> { [key] = new(Resource(body), [], []) };
                if (mixed) resources.Add(new(ResourceTypes.Lua, 7), new([1], [], []));
                File.WriteAllBytes(Path.Combine(data, patch), ResourceArchive.Write(resources).Archive);
                return new(id, id, "1", "", false, folder, [], [], [patch]) { Lua = true };
            }

            var incompatible = Fixture("lua51", lua51);
            var matching = Fixture("luajit", jit);
            var mixed = Fixture("mixed", lua51, true);
            var text = Fixture("source", "return 1"u8.ToArray());
            var undeclared = Fixture("undeclared", lua51);
            File.Delete(Path.Combine(undeclared.Folder, "hellforge-lua.json"));
            ModManifest[] all = [incompatible, matching, mixed, text, undeclared];
            var target = new LuaBytecode.TargetProfile(LuaBytecode.Family.LuaJit);
            check(LuaBytecodePreflight.Evaluate(all, target, "test").Select(skip => skip.Id).SequenceEqual([incompatible.Id]),
                "Only the required bytecode with a proven family mismatch should be excluded.");
            check(LuaBytecodePreflight.Evaluate(all, null, "unknown").Count == 0, "Unknown game profiles must keep all mods.");
            check(!LuaBytecodePreflight.Eligible(incompatible, new HashSet<string> { incompatible.Id }),
                "A host mod must not be skipped.");
        });
    }
}
