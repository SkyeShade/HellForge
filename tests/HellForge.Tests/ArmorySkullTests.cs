using System.Buffers.Binary;
using HellForge.Core.GameData;

static class ArmorySkullTests
{
    public static void Register(Action<string, Action> test, Action<bool, string> check, string root)
    {
        test("The Armory stages the installed texture's streamed top mip without an editor cache or a mod", () =>
        {
            var game = Path.Combine(root, "skull-game");
            var cache = Path.Combine(root, "skull-cache");
            var session = Directory.CreateDirectory(Path.Combine(root, "skull-session")).FullName;
            var ticket = Path.Combine(session, ArmorySkull.TicketName);
            var key = new ResourceKey(ResourceTypes.Texture, ArmorySkull.Texture);
            var main = new byte[0xC0 + 148];
            var dds = main.AsSpan(0xC0);
            "DDS "u8.CopyTo(dds);
            foreach (var (offset, value) in new[] { (4, 124), (12, 64), (16, 64), (28, 7), (128, 77), (132, 3), (140, 1) })
                BinaryPrimitives.WriteInt32LittleEndian(dds[offset..], value);
            "DX10"u8.CopyTo(dds[84..]);
            var stream = new byte[5488];
            var tail = new byte[1392];
            Array.Fill(tail, (byte)57);
            tail.CopyTo(stream, 4096);
            for (int i = 0; i < 4096; i += 16) { stream[i] = 97; stream[i + 9] = 0xf8; }
            void Source(ResourceKey source, ResourceParts parts)
            {
                var packed = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts> { [source] = parts });
                DataBuilderTests.WriteBundles(game, new() { ["1111111111111111"] = packed.Archive,
                    ["1111111111111111.gpu_resources"] = packed.Gpu, ["1111111111111111.stream"] = packed.Stream });
            }
            Source(key, new(main, tail, stream));
            check(ArmorySkull.Prepare(game, cache, session, "test-a"), "Cold local extraction failed.");
            var first = File.ReadAllText(ticket);
            var pixels = File.ReadAllBytes(Path.Combine(cache, first + ".rgba"));
            check(first.Length == 64 && pixels.Length == 64 * 64 * 4 &&
                Enumerable.Range(0, 4096).All(i => pixels.AsSpan(i * 4, 4).SequenceEqual(new byte[] { 255, 0, 0, 97 })),
                "The full streamed red and alpha channels should survive; the smaller GPU mip is different.");
            check(ArmorySkull.Prepare(game, cache, session, "test-a") && File.ReadAllText(ticket) == first, "Unchanged inputs must reuse the key.");
            check(ArmorySkull.Prepare(game, cache, session, "test-b") && File.ReadAllText(ticket) != first, "The build must participate in the key.");
            stream[0] = 159;
            Source(key, new(main, tail, stream));
            check(ArmorySkull.Prepare(game, cache, session, "test-a") && File.ReadAllText(ticket) != first, "Changed source reused the old cache.");
            var updated = Path.Combine(cache, File.ReadAllText(ticket) + ".rgba");
            check(File.ReadAllBytes(updated)[3] == 159, "Changed stock alpha did not reach the staged icon.");
            File.WriteAllBytes(updated, [0]);
            check(ArmorySkull.Prepare(game, cache, session, "test-a") && File.ReadAllBytes(updated)[3] == 159, "Damaged local cache was not repaired.");
            Source(new ResourceKey(ResourceTypes.Texture, 2), new(main, tail, stream));
            check(!ArmorySkull.Prepare(game, cache, session, "test-a") && !File.Exists(ticket), "Missing stock art must remove the session ticket.");
            Source(key, new(main, tail, stream[..4096]));
            check(!ArmorySkull.Prepare(game, cache, session, "test-a") && !File.Exists(ticket), "Incomplete stream must leave the text-only fallback.");
            main[0xC0 + 128] = 71;
            Source(key, new(main, tail, stream));
            check(!ArmorySkull.Prepare(game, cache, session, "test-a") && !File.Exists(ticket), "Wrong format must not stage art.");
        });
    }
}
