using System.Buffers.Binary;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using HellForge.Core;
using HellForge.Core.GameData;

// The mod data builder against a synthetic game data folder (DSAR bundles and a DSAA index written here). The expected
// digests come from HD2Runtime's Python tools for the same inputs (artifacts/registry/build_talon_liberator.py's
// make_archive_with_streams, hd2_model.lut_mips and hd2_image.icon_family), so the port builds the same bytes.
static class DataBuilderTests
{
    public static void Register(Action<string, Action> test, Action<bool, string> check, Action<Action> reject, string root)
    {
        test("The archive writer lays out resources as the game's archives (as the Python builders do)", () =>
        {
            var resources = new Dictionary<ResourceKey, ResourceParts>
            {
                [new(1, 5)] = new("abc"u8.ToArray(), Enumerable.Repeat((byte)1, 70).ToArray(), []),
                [new(1, 2)] = new(Enumerable.Repeat((byte)'x', 300).ToArray(), [], "st"u8.ToArray()),
                [new(ResourceTypes.Material, 9)] = new("m"u8.ToArray(), [], []),
            };
            var (archive, gpu, stream) = ResourceArchive.Write(resources);
            check(Sha(archive) == "F003B3E8E19937B34A9D055B7368D64C2E1649FA04F7909A98EF24858DBF4F59" && archive.Length == 833 &&
                Sha(gpu) == "0B208C7C876A86422D39C33964CECFEDF1E888A673BB00F7ECEFE243C47870A6" &&
                Sha(stream) == "19D50BCAB17C897DD880A362BA30C5531927120D2D71B97DCB535EE5EC3F91F1", "The archive differs from make_archive_with_streams.");
            var read = ResourceArchive.Read(archive, gpu, stream);
            check(read.Count == 3 && resources.All(r => read[r.Key].Main.SequenceEqual(r.Value.Main) && read[r.Key].Gpu.SequenceEqual(r.Value.Gpu) &&
                read[r.Key].Stream.SequenceEqual(r.Value.Stream)), "The archive does not read back.");
            check(ResourceTypes.Unit == 0xE0A48D0BE9A7453F && ResourceTypes.Material == 0xEAC0B497876ADEDF && ResourceTypes.Texture == 0xCD4238C6A0C69E32 &&
                ResourceTypes.Particles == 0xA8193123526FAD64, "Type names hash differently from the game's.");
        });

        test("A live change's hot package: new names as they are, loaded names under names of their own and overridden, a removed mod's bytes back", () =>
        {
            var game = Path.Combine(root, "live-data-game");
            WriteGameData(game);
            static string Patch(string folder, string name, Dictionary<ResourceKey, ResourceParts> resources)
            {
                Directory.CreateDirectory(folder);
                var (archive, gpu, stream) = ResourceArchive.Write(resources);
                var main = Path.Combine(folder, name);
                File.WriteAllBytes(main, archive);
                File.WriteAllBytes(main + ".gpu_resources", gpu);
                File.WriteAllBytes(main + ".stream", stream);
                return main;
            }
            var material = new ResourceKey(ResourceTypes.Material, 0x1111);
            var texture = new ResourceKey(ResourceTypes.Texture, 0x9999);
            var unit = new ResourceKey(ResourceTypes.Unit, 0x3333);
            var particles = new ResourceKey(ResourceTypes.Particles, 0x7777);
            var added = Patch(Path.Combine(root, "live-data-add"), "1111111111111111.patch_0", new()
            {
                [material] = new("new material"u8.ToArray(), [], []), /* the game's own: overridden */
                [texture] = new("new texture"u8.ToArray(), [1, 2], []), /* new: as it is */
            });
            var removed = Patch(Path.Combine(root, "live-data-remove"), "1111111111111111.patch_0", new()
            {
                [unit] = new("mod unit"u8.ToArray(), [], []),           /* the game's own: its bytes back */
                [particles] = new("mod particles"u8.ToArray(), [], []), /* the mod's own: left */
            });
            var data = LiveData.Build(game, [], [new("adds", [added])], [new("goes", [removed])], "seed");
            var id = data.PackageId!;
            var files = data.Files;
            check(id.Length == 16 && files.Count == 3 && files[^1] == Path.Combine(game, id) && files.All(File.Exists), "The package's files are wrong.");
            var package = ResourceArchive.Read(File.ReadAllBytes(files[^1]), File.ReadAllBytes(files[0]), File.ReadAllBytes(files[1]));
            var overrides = data.Lines.Where(l => l[0] == "modres").ToDictionary(l => Convert.ToUInt64(l[3], 16), l => Convert.ToUInt64(l[4], 16));
            check(data.Lines[0].SequenceEqual(["moddata", "-", id]) && overrides.Count == 2 && data.Lines.All(l => l[1] == "-"), "The package's lines are wrong.");
            check(package.Count == 3 && package[texture].Main.SequenceEqual("new texture"u8.ToArray()) &&
                package[new(ResourceTypes.Material, overrides[material.Name])].Main.SequenceEqual("new material"u8.ToArray()) &&
                !package.ContainsKey(material) && !package.Keys.Any(k => k.Name == particles.Name), "The package's resources are wrong.");
            using (var reader = new GameDataReader(game))
                check(package[new(ResourceTypes.Unit, overrides[unit.Name])].Main.SequenceEqual(reader.Read(reader.Find([unit])[unit]).Main), "The game's unit did not come back.");
            check(LiveData.Build(game, [], [], [], "empty").PackageId == null, "An empty change made a package.");
        });

        test("Colour curves: warm keys turn blue (or towards a colour), everything else is kept", () =>
        {
            var floats = new List<float> { 3f, 10000f, 0.25f };
            floats.AddRange([0f, 0.5f, 0.9f, .. Enumerable.Repeat(10000f, 7)]);
            floats.AddRange([255f, 184f, 15f, 255f, 255f, 255f, 40f, 80f, 200f, .. Enumerable.Repeat(0f, 21)]);
            floats.AddRange([255f, 184f, 15f]);
            var effect = Floats(floats);
            var original = effect.ToArray();
            check(ResourceEdits.RecolourCurves(effect, ResourceEdits.WarmToBlue) == 1, "Only the curve's one warm key is recoloured.");
            var after = Enumerable.Range(0, floats.Count).Select(i => BinaryPrimitives.ReadSingleLittleEndian(effect.AsSpan(4 * i))).ToArray();
            check(after[13] == 15f && after[14] == (float)(184f * 0.6) && after[15] == 255f, "The warm key is not (b, g x 0.6, r).");
            check(effect.AsSpan(0, 52).SequenceEqual(original.AsSpan(0, 52)) && effect.AsSpan(64).SequenceEqual(original.AsSpan(64)), "Other floats changed.");
            var tinted = original.ToArray();
            ResourceEdits.RecolourCurves(tinted, ResourceEdits.TowardsColour([0, 1, 0.5]));
            check(BinaryPrimitives.ReadSingleLittleEndian(tinted.AsSpan(52)) == 0f && BinaryPrimitives.ReadSingleLittleEndian(tinted.AsSpan(56)) == 255f &&
                BinaryPrimitives.ReadSingleLittleEndian(tinted.AsSpan(60)) == 127.5f, "A colour target does not keep the key's brightness.");
            check(ResourceEdits.RecolourCurves(Floats([1f, 2f, 3f]), ResourceEdits.WarmToBlue) == 0, "Something that is no curve was recoloured.");
        });

        test("Material colours, references and colour lookup textures are edited only where expected", () =>
        {
            var material = Material(0x2222);
            ResourceEdits.SetMaterialColours(material, new Dictionary<uint, double[]> { [0x5086EEA5] = [0.1, 0.55, 1.0] });
            check(BinaryPrimitives.ReadSingleLittleEndian(material.AsSpan(0xBC + 16)) == 0.1f && BinaryPrimitives.ReadSingleLittleEndian(material.AsSpan(0xBC + 24)) == 1f,
                "The colour is not where the parameter's values are (right after the records).");
            reject(() => ResourceEdits.SetMaterialColours(Material(0x2222), new Dictionary<uint, double[]> { [0x12345678] = [1, 1, 1] }));
            check(ResourceEdits.Replace(material, 0x2222, 0xABCD) == 1 && BinaryPrimitives.ReadUInt64LittleEndian(material.AsSpan(0x8C)) == 0xABCD, "The reference was not replaced.");
            reject(() => ResourceEdits.Replace(material, 0x2222, 1));
            reject(() => ResourceEdits.Replace(Material(0x2222), 0x2222, 1, [0x90]));
            var lut = ResourceEdits.RecolourLut(IconImage.TextureMain(23, 8, 5, 10), Lut(), new(2,
                new Dictionary<int, double[]> { [0] = [0.83, 0.62, 0.18], [3] = [0.1, 0.2, 0.3] },
                new Dictionary<int, IReadOnlyDictionary<int, double[]>> { [5] = new Dictionary<int, double[]> { [1] = [0.5, 0.25, 0.125] } }));
            check(Sha(lut) == "580472BB9719E8FAD740A2E60DE80BF1BCF3BBBA13B56860949E008A50A8CBF7", "The LUT differs from hd2_model.lut_mips.");
            reject(() => ResourceEdits.RecolourLut(IconImage.TextureMain(23, 8, 5), Lut(), new(null, new Dictionary<int, double[]>(), new Dictionary<int, IReadOnlyDictionary<int, double[]>>())));
        });

        test("Stratagem icons build as hd2_image.py builds them: texture and GUI material", () =>
        {
            var png = Png(IconPixels());
            check(IconImage.ReadPng(png).Rgba.SequenceEqual(IconPixels()), "The PNG reader decoded other pixels.");
            const ulong name = 0x0123456789ABCDEF;
            var raw = IconImage.Family(png, name);
            var texture = raw[new(ResourceTypes.Texture, name)];
            check(Sha(texture.Main) == "4900AA6319D000D3F481B783B3C001164FACC32D494CE86CB2B470303B96BDF1" &&
                Sha(texture.Gpu) == "E39C5E78DC86FF2AF42EE0434FF80A6C5678AE5E56EA82C3FA9C9E4BECD89CA8", "The raw icon texture differs from icon_texture.");
            check(Sha(raw[new(ResourceTypes.Material, name)].Main) == "45202ECCE7AAF6F05F15806F796B822A101554FE8D2D2BA263ABFEC4E3831526", "The icon material differs from icon_material.");
            check(Sha(IconImage.Family(png, name, "auto")[new(ResourceTypes.Texture, name)].Gpu) == "23274C266E4B87E5006E1D88717706839AB4A26F495B95B0C35099DFAB1970C6",
                "The converted icon masks differ from icon_masks.");
            reject(() => IconImage.Family(Png(new byte[64 * 64 * 4], 64), name));
            // "image": BC3 (DXGI 77, as the UI atlas pages) with the full mip chain; transparency kept.
            var image = IconImage.Family(png, name, "image")[new(ResourceTypes.Texture, name)];
            var mipBytes = Enumerable.Range(0, 9).Sum(level => Math.Max(1, (256 >> level) / 4) * Math.Max(1, (256 >> level) / 4) * 16);
            check(BitConverter.ToInt32(image.Main, 0xC4 + 124) == 77 && image.Gpu.Length == mipBytes, "The image icon is not BC3 with its mips.");
            var clear = new byte[256 * 256 * 4];
            var clearBlock = IconImage.Family(Png(clear), name, "image")[new(ResourceTypes.Texture, name)].Gpu;
            check(clearBlock[0] == 0 && clearBlock[1] == 0, "A transparent picture did not stay transparent.");
            reject(() => IconImage.Family(png, name, "masks"));
            var corrupt = png.ToArray();
            corrupt[40] ^= 1;
            reject(() => IconImage.ReadPng(corrupt));
            // A zlib bomb: a 256 x 256 header over 64 MB of zeros (about 64 KB compressed) is refused once the header's
            // size is inflated, and a header claiming 8192 x 8192 at 16-bit RGBA is refused before anything inflates.
            var bomb = new MemoryStream();
            using (var zlib = new ZLibStream(bomb, CompressionLevel.Optimal, leaveOpen: true))
            {
                var zeros = new byte[1 << 20];
                for (var i = 0; i < 64; i++) zlib.Write(zeros);
            }
            var clock = System.Diagnostics.Stopwatch.StartNew();
            reject(() => IconImage.ReadPng(PngOf(256, 256, 8, 6, bomb.ToArray())));
            reject(() => IconImage.ReadPng(PngOf(8192, 8192, 16, 6, bomb.ToArray())));
            check(clock.Elapsed < TimeSpan.FromSeconds(2), $"The bombs took {clock.ElapsedMilliseconds} ms to refuse.");
            check(Lz4.DecompressBlock([0x41, (byte)'a', (byte)'b', (byte)'c', (byte)'d', 4, 0, 0x10, (byte)'x'], 10).SequenceEqual("abcdabcdax"u8.ToArray()), "LZ4 matches decode wrongly.");
        });

        test("A game array texture takes layers of a mod's own after its own (the weapons' camouflage tiler)", () =>
        {
            byte[] Fill(byte v) => Enumerable.Repeat(v, 16 * 16 * 4).ToArray();
            var game = TextureImage.Build([Png(Fill(10), 16), Png(Fill(20), 16)], "rgba8");
            var whole = TextureImage.Build([Png(Fill(10), 16), Png(Fill(20), 16), Png(Fill(30), 16)], "rgba8");
            var added = TextureImage.AppendLayers(game, [Png(Fill(30), 16)]);
            check(added.Gpu.SequenceEqual(whole.Gpu) && added.Main.SequenceEqual(whole.Main), "The added layer is not after the game's two, in the game's header with 3 layers.");
            check(BitConverter.ToInt32(added.Main, 0xC4 + 136) == 3 && BitConverter.ToInt32(game.Main, 0xC4 + 136) == 2, "The layer count is wrong.");
            reject(() => TextureImage.AppendLayers(game, [Png(new byte[8 * 8 * 4], 8)]));
            reject(() => TextureImage.AppendLayers(game with { Stream = [1] }, [Png(Fill(30), 16)]));
            reject(() => TextureImage.AppendLayers(game with { Gpu = game.Gpu[..^4] }, [Png(Fill(30), 16)]));
            reject(() => TextureImage.AppendLayers(TextureImage.Build([Png(Fill(10), 16)], "bc4") with { Main = TextureImage.Main(16, 16, 5, 98, 0, 1) }, [Png(Fill(30), 16)]));
            // A LUT cell of four values sets alpha too (column 21's camouflage layer); three keep the game's alpha.
            var lut = ResourceEdits.RecolourLut(IconImage.TextureMain(23, 8, 5, 10), Lut(), new(null,
                new Dictionary<int, double[]> { [21] = [216.625, -1, 1.2, 5] }, new Dictionary<int, IReadOnlyDictionary<int, double[]>> { [1] = new Dictionary<int, double[]> { [0] = [0.5, 0.25, 0.125] } }));
            var gpu = ResourceEdits.RecolourLut(IconImage.TextureMain(23, 8, 5, 10), Lut(), new(null, new Dictionary<int, double[]>(), new Dictionary<int, IReadOnlyDictionary<int, double[]>>()));
            check((float)BinaryPrimitives.ReadHalfLittleEndian(lut.AsSpan((2 * 23 + 21) * 8 + 6)) == 5f && (float)BinaryPrimitives.ReadHalfLittleEndian(lut.AsSpan((2 * 23 + 21) * 8 + 2)) == -1f,
                "Column 21's alpha and a negative value were not written.");
            check(lut.AsSpan(23 * 8 + 6, 2).SequenceEqual(gpu.AsSpan(23 * 8 + 6, 2)), "A three-value cell changed alpha.");
        });

        test("Data specs are checked: fields, names, archives, colours and input files", () =>
        {
            var folder = Path.Combine(root, "data-spec-checks");
            Directory.CreateDirectory(folder);
            File.WriteAllBytes(Path.Combine(folder, "icon.png"), Png(IconPixels()));
            void Refused(string patch, string reason)
            {
                File.WriteAllText(Path.Combine(folder, DataSpecs.FileName), $$"""{"format":1,"patches":[{{patch}}]}""");
                try { DataSpecs.Load(folder); }
                catch (InvalidDataException error) { check(error.Message.Contains(reason), $"Refused for another reason: {error.Message}"); return; }
                throw new Exception("Accepted: " + patch);
            }
            const string copy = """{"type":"unit","copy":"0x3333","name":"test/mod/unit"}""";
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"unit","copy":"0x3333","name":"test/mod/unit","colour":[1,1,1]}]}""", "unknown field colour");
            Refused("""{"archives":["NOTHEX"],"resources":[""" + copy + "]}", "16 lowercase hex");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"unit","copy":"0x3333","name":"unit"}]}""", "the mod's own resource path");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"unit","copy":"0x3333","include":["0x1"]}]}""", "exactly one of copy, include, icon, texture, animations, model, sounds, edit or shader");
            Refused("""{"archives":["1111111111111111"],"resources":[{"icon":"../icon.png","name":"test/mod/icon"}]}""", "a .png file in the mod folder");
            Refused("""{"archives":["1111111111111111"],"resources":[{"icon":"missing.png","name":"test/mod/icon"}]}""", "missing.png is missing");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"particles","copy":"0x1","name":"test/mod/fx","curves":{"preset":"pink"}}]}""", "warm-to-blue");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"material","copy":"0x1","name":"test/mod/m","colours":{"0x1":[1,2]}}]}""", "a colour is");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"unit","copy":"0xZZ","name":"test/mod/unit"}]}""", "0x<up to 16 hex digits>");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"material","edit":"0x1","layers":["icon.png"]}]}""", "layers is for a texture edit");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"texture","edit":"0x1","layers":[]}]}""", "a list of .png files");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"texture","edit":"0x1","layers":["icon.png"],"bytes":[]}]}""", "an edit of its own");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"texture","copy":"0x1","name":"test/mod/lut","lut":{"columns":{"21":[1,2,3,4,5]}}}]}""", "a cell is");
            File.WriteAllText(Path.Combine(folder, DataSpecs.FileName), """{"format":1,"patches":[{"archives":["1111111111111111"],"resources":[{"type":"texture","edit":"0xF8B2508E99FB9F28","layers":["icon.png"]},""" +
                """{"type":"texture","copy":"0x1","name":"test/mod/lut","lut":{"columns":{"21":[216.625,-1,1.2,5]}}}]}]}""");
            var layered = DataSpecs.Load(folder)!;
            check(layered.Patches[0].Resources[0] is EditResource { Id: 0xF8B2508E99FB9F28, Layers: ["icon.png"] } && layered.Inputs.Contains("icon.png") &&
                layered.Patches[0].Resources[1] is CopyResource { Lut.Columns: var columns } && columns[21] is [216.625, -1, 1.2, 5], "A layers edit or a four-value LUT cell did not parse.");
            check(DataSpecs.Unchecked(layered) != null, "Adding layers to a game texture is not counted as an edit of the game's data.");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"material","edit":"0x1","slots":{"0x1":"m_weapon"}}]}""", "slots is for a unit edit");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"unit","edit":"0x1","slots":{"0x1":"m_weapon","0x2":"0x7C4A4A11"}}]}""", "two slots take one id");
            Refused("""{"archives":["1111111111111111"],"resources":[{"type":"unit","edit":"0x1","slots":{"0x1":"0x"}}]}""", "a slot is 0x<8 hex digits>");
            File.WriteAllText(Path.Combine(folder, DataSpecs.FileName), """{"format":1,"patches":[{"archives":["1111111111111111"],"resources":[{"type":"unit","edit":"0xA6A735ACCB4A327F","slots":{"0x7E928657":"m_weapon"}}]}]}""");
            var slotted = DataSpecs.Load(folder)!;
            check(slotted.Patches[0].Resources[0] is EditResource { Slots: { } slots } && slots[0x7E928657] == 0x7C4A4A11 && DataSpecs.Unchecked(slotted) != null,
                "A slots edit did not parse to m_weapon's id, or is not counted as an edit of the game's data.");
            File.WriteAllText(Path.Combine(folder, DataSpecs.FileName), """{"format":1,"patches":[{"archives":["1111111111111111"],"resources":[""" + copy +
                "," + """{"icon":"icon.png","name":"test/mod/icon","prepare":"auto"}]}]}""");
            var spec = DataSpecs.Load(folder)!;
            check(spec.Inputs.SequenceEqual(["icon.png"]) && spec.Patches[0].Resources[0] is CopyResource { From: 0x3333, Type: var type } && type == ResourceTypes.Unit,
                "A valid spec did not parse.");
        });

        test("A mod's own mesh: OBJ faces are triangulated, turned Z-up with V flipped, and a unit copy names the file", () =>
        {
            var mesh = UnitMesh.ReadObj("""
                # a square and a triangle, Y-up
                v 0 0 0
                v 1 0 0
                v 1 1 0
                v 0 1 0
                v 0 0 -2
                vt 0 0
                vt 1 1
                vn 0 0 1
                f 1/1/1 2/1/1 3/2/1 4/2/1
                f -5 -4 -1
                """, 0.5, true);
            check(mesh.Triangles.Count == 9 && mesh.Positions.Count == 7, $"Quad as 2 triangles plus 1: {mesh.Triangles.Count / 3} triangles, {mesh.Positions.Count} vertices.");
            check(mesh.Positions[2] is [0.5, -0.0, 0.5] && mesh.Positions[6] is [0.0, 1.0, 0.0], "Scaled and turned Z-up: (x, -z, y).");
            check(mesh.Uvs[0] is [0.0, 1.0] && mesh.Uvs[2] is [1.0, 0.0], "V is flipped for the game.");
            // the triangle (0,0,0) (0.5,0,0) (0,1,0) after the turn lies flat: its face normal points up (+Z)
            check(mesh.Normals[0] is [0.0, -1.0, 0.0] && mesh.Normals[4] is { Length: 3 } faceNormal && faceNormal[0] == 0 && faceNormal[1] == 0 && faceNormal[2] > 0,
                "Given normals turn with the mesh; a corner without one takes its face's.");
            reject(() => UnitMesh.ReadObj("v 0 0 0\nf 1 2 3\n", 1, true));
            reject(() => UnitMesh.ReadObj("v 0 0 0\n", 1, true));

            var folder = Directory.CreateDirectory(Path.Combine(root, "mesh-spec")).FullName;
            Directory.CreateDirectory(Path.Combine(folder, "models"));
            File.WriteAllText(Path.Combine(folder, "models", "cube.obj"), "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
            string Spec(string mesh, string type = "unit") =>
                $$"""{"format":1,"patches":[{"archives":["1111111111111111"],"resources":[{"type":"{{type}}","copy":"0x3333","name":"test/mod/unit","mesh":{{mesh}}}]}]}""";
            File.WriteAllText(Path.Combine(folder, DataSpecs.FileName), Spec("""{"obj":"models/cube.obj","scale":2,"yUp":false}"""));
            var spec = DataSpecs.Load(folder)!;
            check(spec.Inputs.SequenceEqual(["models/cube.obj"]) && spec.Patches[0].Resources[0] is CopyResource { Mesh: { Obj: "models/cube.obj", Scale: 2, YUp: false, UnitSpace: false } },
                "The mesh and its file are part of the spec (and of its cache key).");
            File.WriteAllText(Path.Combine(folder, DataSpecs.FileName), Spec("""{"obj":"models/cube.obj","unitSpace":true}"""));
            check(DataSpecs.Load(folder)!.Patches[0].Resources[0] is CopyResource { Mesh: { UnitSpace: true, YUp: true } }, "unitSpace is read.");
            foreach (var (bad, why) in new[] { (Spec("""{"obj":"../cube.obj"}"""), "an .obj file in the mod folder"), (Spec("""{"obj":"models/none.obj"}"""), "is missing"),
                (Spec("""{"obj":"models/cube.obj"}""", "material"), "mesh is for a unit copy"), (Spec("""{"obj":"models/cube.obj","scale":0}"""), "scale is a positive number"),
                (Spec("""{"obj":"models/cube.obj","unitSpace":1}"""), "unitSpace is true or false") })
            {
                File.WriteAllText(Path.Combine(folder, DataSpecs.FileName), bad);
                try { DataSpecs.Load(folder); throw new Exception("Accepted: " + bad); }
                catch (InvalidDataException error) { check(error.Message.Contains(why), "Refused for another reason: " + error.Message); }
            }
        });

        test("A data spec builds from the game data, is cached per game data and spec, staged, and counted by its spec", () =>
        {
            var install = new InstallLayout(Path.Combine(root, "data-install"));
            install.Create("12345");
            var gameData = Path.Combine(install.Game, "data");
            WriteGameData(gameData);
            var mods = Path.Combine(install.Root, "mods");
            var folder = Path.Combine(mods, "data-mod");
            Directory.CreateDirectory(folder);
            File.WriteAllText(Path.Combine(folder, ModCatalog.ManifestName), """{"format":1,"id":"test.data","name":"Data","version":"1"}""");
            File.WriteAllBytes(Path.Combine(folder, "icon.png"), Png(IconPixels()));
            void Spec(string colour, string extra = "") => File.WriteAllText(Path.Combine(folder, DataSpecs.FileName), """
                {"format":1,"patches":[
                  {"archives":["1111111111111111"],"resources":[
                    {"type":"unit","copy":"0x3333","name":"test/mod/unit","replace":[{"from":"0x1111","to":"test/mod/material","at":["0x40"]}]},
                    {"type":"material","copy":"0x1111","name":"test/mod/material","expect":{"0x18":"0xDED20067E81BFC4F"},
                     "replace":[{"from":"0x2222","to":"test/mod/lut"}],"colours":{"0xB4138578":COLOUR}},
                    {"type":"texture","copy":"0x2222","name":"test/mod/lut","lut":{"zonesFrom":2,"columns":{"0":[0.83,0.62,0.18]}}},
                    {"type":"particles","copy":"0x4444","name":"test/mod/bolt","curves":{"preset":"warm-to-blue","keys":1}},
                    {"type":"wwise_bank","include":["0x5555"]},
                    {"icon":"icon.png","name":"test/mod/icon"}EXTRA]},
                  {"archives":["1111111111111111","2222222222222222"],"resources":[{"type":"wwise_bank","include":["0x5555"]}]}]}
                """.Replace("COLOUR", colour).Replace("EXTRA", extra));
            Spec("[0,0.35,1]");
            var (loaded, problems) = ModCatalog.Load(mods);
            check(problems.Count == 0 && loaded.Single().HasDataSpec, "The data mod did not load: " + string.Join(" | ", problems));
            var digest = ModCatalog.Digest(loaded);
            reject(() => ModStaging.Stage(install, loaded));

            var (ready, failed) = ModDataCache.Prepare(install, loaded);
            check(failed.Count == 0 && ready.Single().GeneratedData is { } generated && Directory.Exists(generated), "The data was not built: " + string.Join(" | ", failed));
            var output = ready.Single().GeneratedData!;
            var built = ResourceArchive.Read(File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0")),
                File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0.gpu_resources")), File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0.stream")));
            ulong H(string name) => EngineHash.Murmur64A(Encoding.UTF8.GetBytes(name));
            var unit = built[new(ResourceTypes.Unit, H("test/mod/unit"))];
            check(BinaryPrimitives.ReadUInt64LittleEndian(unit.Main.AsSpan(0x40)) == H("test/mod/material") && unit.Gpu.SequenceEqual(Enumerable.Repeat((byte)7, 100)),
                "The unit copy does not name the material copy or lost its GPU part.");
            var material = built[new(ResourceTypes.Material, H("test/mod/material"))].Main;
            check(BinaryPrimitives.ReadUInt64LittleEndian(material.AsSpan(0x8C)) == H("test/mod/lut") && BinaryPrimitives.ReadSingleLittleEndian(material.AsSpan(0xC0)) == 0.35f,
                "The material copy is not edited.");
            check(built[new(ResourceTypes.Particles, H("test/mod/bolt"))].Main.AsSpan(4 * 11, 4).SequenceEqual(BitConverter.GetBytes(15f)), "The bolt is not blue.");
            check(built[new(ResourceTypes.Hash("wwise_bank"), 0x5555)].Stream.SequenceEqual(Enumerable.Repeat((byte)9, 40)) &&
                built[new(ResourceTypes.Hash("wwise_bank"), 0x5555)].Main.SequenceEqual("bank-first"u8.ToArray()), "The included bank is not the first archive's.");
            check(built.ContainsKey(new(ResourceTypes.Texture, H("test/mod/icon"))) && built.ContainsKey(new(ResourceTypes.Material, H("test/mod/icon"))) && built.Count == 8,
                "The icon's texture or material is missing.");
            // the unit copy's physics, under its name and naming it inside (the game files physics by that), nothing else moved
            var physics = built[new(ResourceTypes.Physics, H("test/mod/unit"))].Main;
            check(new[] { 0x08, 0x38, 0x40 }.All(at => BinaryPrimitives.ReadUInt64LittleEndian(physics.AsSpan(at)) == H("test/mod/unit")) &&
                BinaryPrimitives.ReadUInt64LittleEndian(physics) == ResourceTypes.Physics && BinaryPrimitives.ReadUInt64LittleEndian(physics.AsSpan(0x50)) == 0x3333,
                "The physics copy does not name its unit.");
            check(File.Exists(Path.Combine(output, "1111111111111111.patch_1")) && File.Exists(Path.Combine(output, "2222222222222222.patch_0.stream")),
                "The second patch is not numbered per archive.");

            check(!ModDataCache.Ensure(install, loaded.Single(), () => throw new Exception("Rebuilt an up-to-date cache.")).Built, "The cache was not reused.");
            check(ModCatalog.Digest(ModCatalog.Load(mods).Mods) == digest, "Generated data changed the modlist code.");
            // Staged after the patch already in the game's data folder.
            var staged = ModStaging.Stage(install, ready);
            check(staged.SequenceEqual(["1111111111111111.patch_1", "1111111111111111.patch_1.gpu_resources", "1111111111111111.patch_1.stream",
                "1111111111111111.patch_2", "1111111111111111.patch_2.gpu_resources", "1111111111111111.patch_2.stream",
                "2222222222222222.patch_0", "2222222222222222.patch_0.gpu_resources", "2222222222222222.patch_0.stream"]), "Staged: " + string.Join(", ", staged));
            check(File.ReadAllBytes(Path.Combine(gameData, "1111111111111111.patch_2")).SequenceEqual(File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_1"))),
                "The generated patches were staged out of order.");
            ModStaging.Unstage(install);

            Spec("[0,0.5,1]");
            check(ModCatalog.Digest(ModCatalog.Load(mods).Mods) != digest, "A changed spec kept the modlist code.");
            using (var game = new GameDataReader(gameData))
                check(ModDataCache.Ensure(install, ModCatalog.Load(mods).Mods.Single(), () => game).Built, "A changed spec reused the old data.");
            check(Directory.GetDirectories(Path.Combine(ModDataCache.Folder(install), "test.data")).Length == 1, "The stale cache was kept.");

            Spec("[0,0.5,1]", """,{"type":"texture","include":["0x9999"]}""");
            var (_, missing) = ModDataCache.Prepare(install, ModCatalog.Load(mods).Mods);
            check(missing.Single().Contains("not in the game data: texture 0x0000000000009999"), "A missing resource was not reported: " + string.Join(" | ", missing));
            Spec("[0,0.5,1]", """,{"type":"unit","copy":"0x3333","name":"test/mod/taken"}""");
            var (none, taken) = ModDataCache.Prepare(install, ModCatalog.Load(mods).Mods);
            check(none.Count == 0 && taken.Single().Contains("the game's own resources"), "A copy took a game resource's name: " + string.Join(" | ", taken));
        });

        test("A data spec edits another mod's own resources: built from that mod's files, staged right after it, rebuilt when it changes", () =>
        {
            var install = new InstallLayout(Path.Combine(root, "mod-source-install"));
            install.Create("12345");
            WriteGameData(Path.Combine(install.Game, "data"));
            var mods = Path.Combine(install.Root, "mods");
            var unit = new ResourceKey(ResourceTypes.Unit, 0x7777);
            void Patch(string file, byte first, byte last)
            {
                var (archive, gpu, stream) = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts> { [unit] = new("other mod's unit"u8.ToArray(), [first, 8, 8, last], []) });
                File.WriteAllBytes(file, archive);
                File.WriteAllBytes(file + ".gpu_resources", gpu);
                File.WriteAllBytes(file + ".stream", stream);
            }
            var source = Path.Combine(mods, "source");
            Directory.CreateDirectory(Path.Combine(source, "data"));
            File.WriteAllText(Path.Combine(source, ModCatalog.ManifestName), """{"format":1,"id":"test.source","name":"Source","version":"1"}""");
            Patch(Path.Combine(source, "data", "1111111111111111.patch_0"), 8, 0); /* under the mod's higher patch: not what the game loads from it */
            Patch(Path.Combine(source, "data", "1111111111111111.patch_1"), 8, 8);
            Patch(Path.Combine(source, "data", "2222222222222222.patch_0"), 8, 8);
            var editor = Path.Combine(mods, "editor");
            Directory.CreateDirectory(editor);
            File.WriteAllText(Path.Combine(editor, ModCatalog.ManifestName), """{"format":1,"id":"test.editor","name":"Editor","version":"1"}""");
            File.WriteAllText(Path.Combine(editor, DataSpecs.FileName), """
                {"format":1,"patches":[
                  {"archives":["1111111111111111"],"resources":[{"type":"wwise_bank","include":["0x5555"]}]},
                  {"resources":[{"type":"unit","edit":"0x7777","bytes":[{"at":"0x0","expect":"08","set":"01"}],"source":{"mod":"test.source"}}]},
                  {"resources":[{"type":"unit","edit":"0x8888","bytes":[{"at":"0x0","expect":"08","set":"01"}],"source":{"mod":"test.source"}}]},
                  {"resources":[{"type":"unit","edit":"0x7777","bytes":[{"at":"0x0","expect":"08","set":"01"}],"source":{"mod":"test.absent"}}]}]}
                """);
            List<ModManifest> Loaded() { var all = ModCatalog.Load(mods).Mods; return [all.Single(m => m.Id == "test.editor"), all.Single(m => m.Id == "test.source")]; }
            var (ready, notes) = ModDataCache.Prepare(install, Loaded());
            check(ready.Count == 2 && notes.Count == 2 && notes[0].Contains("patches[2] is left out: patches[2].resources[0]: test.source does not ship unit 0x0000000000008888") &&
                notes[1].Contains("patches[3] is left out: test.absent is not enabled"), "The patches that cannot be built were not left out with their reasons: " + string.Join(" | ", notes));
            var after = Path.Combine(ready[0].GeneratedData!, ModDataBuilder.AfterFolder, "test.source");
            ResourceParts Built(string file) => ResourceArchive.Read(File.ReadAllBytes(file), File.ReadAllBytes(file + ".gpu_resources"), File.Exists(file + ".stream") ? File.ReadAllBytes(file + ".stream") : [])[unit];
            check(Directory.GetFiles(after).Length == 4 && Built(Path.Combine(after, "1111111111111111.patch_0")).Gpu.SequenceEqual(new byte[] { 1, 8, 8, 8 }) &&
                Built(Path.Combine(after, "2222222222222222.patch_0")).Main.SequenceEqual("other mod's unit"u8.ToArray()),
                "The edit was not built from the other mod's top patch in each bundle it ships the unit in.");

            // the editor loads first, yet its edit comes right after the other mod's patches, as if that mod shipped it
            var gameData = Path.Combine(install.Game, "data");
            var staged = ModStaging.Stage(install, ready);
            check(staged.Count(f => ModCatalog.PatchFile().Match(f).Groups[2].Length == 0) == 6 && File.ReadAllBytes(Path.Combine(gameData, "1111111111111111.patch_4")).SequenceEqual(File.ReadAllBytes(Path.Combine(after, "1111111111111111.patch_0"))) &&
                File.ReadAllBytes(Path.Combine(gameData, "1111111111111111.patch_3")).SequenceEqual(File.ReadAllBytes(Path.Combine(source, "data", "1111111111111111.patch_1"))) &&
                File.ReadAllBytes(Path.Combine(gameData, "2222222222222222.patch_1")).SequenceEqual(File.ReadAllBytes(Path.Combine(after, "2222222222222222.patch_0"))),
                "The edit was not staged right after the other mod's own patches: " + string.Join(", ", staged));
            ModStaging.Unstage(install);

            var again = ModDataCache.Ensure(install, Loaded()[0], () => throw new Exception("Rebuilt an up-to-date cache."), null, Loaded());
            check(!again.Built && again.Notes.Count == 2, "The cache was not reused with its notes.");
            Patch(Path.Combine(source, "data", "1111111111111111.patch_1"), 8, 9);
            using (var game = new GameDataReader(gameData))
            {
                var rebuilt = ModDataCache.Ensure(install, Loaded()[0], () => game, null, Loaded());
                check(rebuilt.Built && Built(Path.Combine(rebuilt.Folder, ModDataBuilder.AfterFolder, "test.source", "1111111111111111.patch_0")).Gpu.SequenceEqual(new byte[] { 1, 8, 8, 9 }),
                    "A new version of the other mod did not build the edit again from its files.");
                var alone = ModDataCache.Ensure(install, Loaded()[0], () => game, null, [Loaded()[0]]);
                check(alone.Built && alone.Notes.Count(n => n.Contains("test.source is not enabled")) == 2 && !Directory.Exists(Path.Combine(alone.Folder, ModDataBuilder.AfterFolder)) &&
                    File.Exists(Path.Combine(alone.Folder, "1111111111111111.patch_0")), "Without the other mod, its edit was not left out alone.");
                Patch(Path.Combine(source, "data", "1111111111111111.patch_1"), 7, 9);
                var stale = ModDataCache.Ensure(install, Loaded()[0], () => game, null, Loaded());
                check(stale.Notes.Any(n => n.Contains("not the expected 08")) && !Directory.Exists(Path.Combine(stale.Folder, ModDataBuilder.AfterFolder)) &&
                    File.Exists(Path.Combine(stale.Folder, "1111111111111111.patch_0")), "An edit that no longer fits the other mod's resource failed more than its patch.");
            }

            void Refused(string patch, string why)
            {
                File.WriteAllText(Path.Combine(editor, DataSpecs.FileName), "{\"format\":1,\"patches\":[" + patch + "]}");
                try { DataSpecs.Load(editor); throw new Exception("Accepted: " + why); }
                catch (InvalidDataException error) { check(error.Message.Contains(why), "Refused for another reason: " + error.Message); }
            }
            const string Edit = """{"type":"unit","edit":"0x7777","bytes":[{"at":"0x0","expect":"08","set":"01"}],"source":{"mod":"test.source"}}""";
            Refused("""{"archives":["1111111111111111"],"resources":[EDIT]}""".Replace("EDIT", Edit), "takes no archives or package");
            Refused("""{"resources":[EDIT,{"type":"wwise_bank","include":["0x5555"]}]}""".Replace("EDIT", Edit), "holds only edits of that one mod's resources");
            Refused("""{"resources":[EDIT,EDIT2]}""".Replace("EDIT2", Edit.Replace("test.source", "test.other")).Replace("EDIT", Edit), "holds only edits of that one mod's resources");
            Refused("""{"resources":[{"type":"unit","edit":"0x7777","bytes":[{"at":"0x0","expect":"08","set":"01"}],"source":"steam"}]}""", "an edit's source is");
            Refused("""{"resources":[EDIT]}""".Replace("EDIT", Edit.Replace("test.source", "Not An Id")), "mod is a mod's id");
        });

        test("A material of a newer build is rebuilt in its shader's layout as the game copy has it, values by name", () =>
        {
            // the game copy's shader: textures A, B; parameters P (scalar), Q (RGB), R (scalar)
            var shader = LaidOut(0, [(0xA, 0x100), (0xB, 0x200)], [(0, 0x50, 0), (2, 0x51, 4), (0, 0x52, 16)], [1, 2, 3, 4, 5]);
            // the newer build's child: a new texture slot first, a new parameter, Q after it, R missing
            var child = LaidOut(0x9999, [(0xE, 0x300), (0xA, 0x101), (0xB, 0x201)], [(0, 0x50, 0), (0, 0x58, 4), (2, 0x51, 8)], [10, 99, 20, 21, 22]);
            var ported = ResourceEdits.MaterialInLayout(child, shader);
            check(ported.Length == shader.Length && BinaryPrimitives.ReadUInt64LittleEndian(ported.AsSpan(0x18)) == 0x9999 &&
                BinaryPrimitives.ReadUInt32LittleEndian(ported.AsSpan(0x10)) == 0, "The port is not a child in the shader's layout.");
            check(BinaryPrimitives.ReadInt32LittleEndian(ported.AsSpan(0x40)) == 2 && BinaryPrimitives.ReadUInt64LittleEndian(ported.AsSpan(0x88 + 8)) == 0x101 &&
                BinaryPrimitives.ReadUInt64LittleEndian(ported.AsSpan(0x88 + 16)) == 0x201, "The textures are not the child's, by slot name.");
            check(Value(ported, 0x50) == 10 && Value(ported, 0x51) == 20 && Value(ported, 0x52) == 5, "Values are not the child's by name (the shader's where it has none).");
            check(BinaryPrimitives.ReadSingleLittleEndian(ported.AsSpan(0x88 + 24 + 60 + 12)) == 22, "An RGB value lost its channels.");
            var same = LaidOut(0x9999, [(0xA, 0x7), (0xB, 0x8)], [(0, 0x52, 0), (2, 0x51, 4), (0, 0x50, 16)], [1, 2, 3, 4, 5]);
            check(ReferenceEquals(ResourceEdits.MaterialInLayout(same, shader), same), "A material already in its shader's layout was rebuilt.");
            reject(() => ResourceEdits.MaterialInLayout(shader, shader));
            reject(() => ResourceEdits.MaterialInLayout(LaidOut(0x9999, [], [(0, 0x50, 64)], [1]), shader));
        });

        test("Resources come from Steam's install with \"source\": \"steam\", new ones only, materials in the copy's layout", () =>
        {
            var folder = Path.Combine(root, "steam-source");
            var game = Path.Combine(folder, "game");
            var steamData = Path.Combine(folder, "steam");
            var shader = LaidOut(0, [(0xA, 0x100)], [(0, 0x50, 0)], [1]);
            WriteBundles(game, new Dictionary<string, byte[]>
            {
                ["1111111111111111"] = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts>
                {
                    [new(ResourceTypes.Material, 0x9999)] = new(shader, [], []),
                    [new(ResourceTypes.Texture, 0x100)] = new([1], [], []),
                }).Archive
            });
            var steamArchive = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts>
            {
                [new(ResourceTypes.Unit, 0x3333)] = new(new byte[0x40], [5, 5], []),
                [new(ResourceTypes.Physics, 0x3333)] = new(Physics(0x3333), [], []),
                [new(ResourceTypes.Material, 0x7777)] = new(LaidOut(0x9999, [(0xE, 0x300), (0xA, 0x101)], [(0, 0x58, 0), (0, 0x50, 4)], [99, 42]), [], []),
                [new(ResourceTypes.Texture, 0x100)] = new([2], [], []),
            });
            WriteBundles(steamData, new() { ["5555555555555555"] = steamArchive.Archive, ["5555555555555555.gpu_resources"] = steamArchive.Gpu });
            var mod = Directory.CreateDirectory(Path.Combine(folder, "mod")).FullName;
            DataSpec Spec(string resources)
            {
                File.WriteAllText(Path.Combine(mod, DataSpecs.FileName), $$"""{"format":1,"patches":[{"archives":["1111111111111111"],"resources":[{{resources}}]}]}""");
                return DataSpecs.Load(mod)!;
            }
            const string port = """{"type":"unit","copy":"0x3333","name":"test/mod/port","source":"steam"},{"type":"material","include":["0x7777"],"source":"steam"}""";
            check(Spec(port).UsesSteam && !Spec("""{"type":"texture","include":["0x100"],"source":"game"}""").UsesSteam, "source did not parse.");
            reject(() => Spec("""{"type":"texture","include":["0x100"],"source":"live"}"""));
            using var gameReader = new GameDataReader(game);
            using var steamReader = new GameDataReader(steamData);
            var output = Path.Combine(folder, "out");
            reject(() => ModDataBuilder.Build(Spec(port), mod, gameReader, output));
            ModDataBuilder.Build(Spec(port), mod, gameReader, output, steamReader);
            var built = ResourceArchive.Read(File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0")),
                File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0.gpu_resources")), []);
            var name = EngineHash.Murmur64A("test/mod/port"u8);
            check(built[new(ResourceTypes.Unit, name)].Gpu.SequenceEqual(new byte[] { 5, 5 }) && built.ContainsKey(new(ResourceTypes.Physics, name)),
                "The unit from Steam was not copied with its physics.");
            var material = built[new(ResourceTypes.Material, 0x7777)].Main;
            check(BinaryPrimitives.ReadInt32LittleEndian(material.AsSpan(0x40)) == 1 && Value(material, 0x50) == 42 &&
                BinaryPrimitives.ReadUInt64LittleEndian(material.AsSpan(0x88 + 4)) == 0x101, "The material from Steam is not in the game copy's shader layout.");
            try { ModDataBuilder.Build(Spec("""{"type":"texture","include":["0x100"],"source":"steam"}"""), mod, gameReader, output + "2", steamReader); throw new Exception("Shadowed."); }
            catch (InvalidDataException error) { check(error.Message.Contains("include them from the game"), "Refused for another reason: " + error.Message); }
            try { ModDataBuilder.Build(Spec("""{"type":"texture","include":["0x4242"],"source":"steam"}"""), mod, gameReader, output + "3", steamReader); throw new Exception("Missing."); }
            catch (InvalidDataException error) { check(error.Message.Contains("0x0000000000004242 (Steam)"), "A missing Steam resource is not named: " + error.Message); }
        });

        test("Resources come from a past build with \"source\": {\"build\": ...}, read from what was fetched into the mod's folder", () =>
        {
            var folder = Path.Combine(root, "past-source");
            if (Directory.Exists(folder)) Directory.Delete(folder, true);
            var game = Path.Combine(folder, "game");
            WriteBundles(game, new Dictionary<string, byte[]>
            {
                ["1111111111111111"] = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts>
                {
                    [new(ResourceTypes.Material, 0x9999)] = new(LaidOut(0, [(0xA, 0x100)], [(0, 0x50, 0)], [1]), [], []),
                    [new(ResourceTypes.Texture, 0x100)] = new([1], [], []),
                }).Archive
            });
            var mod = Directory.CreateDirectory(Path.Combine(folder, "mod")).FullName;
            DataSpec Spec(string resources)
            {
                File.WriteAllText(Path.Combine(mod, DataSpecs.FileName), $$"""{"format":1,"patches":[{"archives":["1111111111111111"],"resources":[{{resources}}]}]}""");
                return DataSpecs.Load(mod)!;
            }

            // A day names the manifest Steam published last on or before it (UTC), from the depot history HellForge ships.
            var history = HellForge.Core.AssetMigration.DepotHistory.Embedded(553853);
            var day = history.Where(h => h.Branch == null && h.Time < new DateTime(2024, 3, 8, 0, 0, 0, DateTimeKind.Utc)).MaxBy(h => h.Time)!;
            var label = $"553853:{day.Manifest}";
            const string cut = """{"type":"unit","copy":"0x3333","name":"test/mod/cut","source":{"build":"2024-03-07"}}""";
            var port = cut + $$$""",{"type":"material","include":["0x7777"],"source":{"build":"{{{label}}}"}}""";
            check(Spec(port).Builds.SequenceEqual([label]), $"the day and the manifest name one build: {string.Join(", ", Spec(port).Builds)}");
            reject(() => Spec("""{"type":"unit","copy":"0x3333","source":{"build":"2023-01-01"}}"""));
            reject(() => Spec("""{"type":"unit","copy":"0x3333","source":{"build":"553853:12345"}}"""));
            reject(() => Spec("""{"type":"unit","copy":"0x3333","source":{"build":"2024-03-07","branch":"x"}}"""));
            check(BuildResources.Wanted(Spec(port))[label].SetEquals([new(ResourceTypes.Unit, 0x3333), new(ResourceTypes.Physics, 0x3333), new(ResourceTypes.Material, 0x7777)]),
                "a unit copy takes its physics too");

            using var gameReader = new GameDataReader(game);
            var output = Path.Combine(folder, "out");
            check(BuildResources.Missing(mod, Spec(port)).SequenceEqual([label]), "nothing is fetched yet");
            try { ModDataBuilder.Build(Spec(port), mod, gameReader, output); throw new Exception("Built without its past resources."); }
            catch (FileNotFoundException error) { check(error.Message.Contains(label), "The build not fetched is not named: " + error.Message); }

            BuildResources.Write(mod, label, new(ResourceTypes.Unit, 0x3333), new(new byte[0x40], [6, 6], []));
            BuildResources.Write(mod, label, new(ResourceTypes.Physics, 0x3333), new(Physics(0x3333), [], []));
            BuildResources.Write(mod, label, new(ResourceTypes.Material, 0x7777),
                new(LaidOut(0x9999, [(0xE, 0x300), (0xA, 0x101)], [(0, 0x58, 0), (0, 0x50, 4)], [99, 42]), [], []));
            check(BuildResources.Missing(mod, Spec(port)).Count == 0, "all fetched");
            var stamp = BuildResources.Stamp(mod, Spec(port));
            ModDataBuilder.Build(Spec(port), mod, gameReader, output);
            var built = ResourceArchive.Read(File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0")),
                File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0.gpu_resources")), []);
            var name = EngineHash.Murmur64A("test/mod/cut"u8);
            check(built[new(ResourceTypes.Unit, name)].Gpu.SequenceEqual(new byte[] { 6, 6 }) && built.ContainsKey(new(ResourceTypes.Physics, name)),
                "The unit of the past build was not copied with its physics.");
            var material = built[new(ResourceTypes.Material, 0x7777)].Main;
            check(Value(material, 0x50) == 42 && BinaryPrimitives.ReadUInt64LittleEndian(material.AsSpan(0x88 + 4)) == 0x101,
                "The material of the past build is not in the game copy's shader layout.");

            // A unit that build has without physics is copied alone; a resource it does not have is refused by name.
            BuildResources.Write(mod, label, new(ResourceTypes.Physics, 0x3333), null);
            check(BuildResources.Stamp(mod, Spec(port)) != stamp, "the cache key follows what was fetched");
            ModDataBuilder.Build(Spec(cut), mod, gameReader, output + "2");
            check(!ResourceArchive.Read(File.ReadAllBytes(Path.Combine(output + "2", "1111111111111111.patch_0")),
                File.ReadAllBytes(Path.Combine(output + "2", "1111111111111111.patch_0.gpu_resources")), []).ContainsKey(new(ResourceTypes.Physics, name)),
                "A physics the build does not have was made up.");
            BuildResources.Write(mod, label, new(ResourceTypes.Texture, 0x4242), null);
            try { ModDataBuilder.Build(Spec($$$"""{"type":"texture","include":["0x4242"],"source":{"build":"{{{label}}}"}}"""), mod, gameReader, output + "3"); throw new Exception("Missing."); }
            catch (InvalidDataException error) { check(error.Message.Contains("0x0000000000004242") && error.Message.Contains(label), "A resource the build lacks is not named: " + error.Message); }

            // An include the game copy has already comes from the game, not a past build.
            BuildResources.Write(mod, label, new(ResourceTypes.Texture, 0x100), new([2], [], []));
            try { ModDataBuilder.Build(Spec($$$"""{"type":"texture","include":["0x100"],"source":{"build":"{{{label}}}"}}"""), mod, gameReader, output + "4"); throw new Exception("Shadowed."); }
            catch (InvalidDataException error) { check(error.Message.Contains("include them from the game"), "Refused for another reason: " + error.Message); }
        });

        test("Animation resources: bones, clips and state machines encode as the game's and read back", () =>
        {
            check(AnimationClip.Quantize(1) == 36043 && AnimationClip.Quantize(0) == 32767 && AnimationClip.QuantizeRotation([0, 0, 0, 1]) == 2149582851u,
                "A scale of 1, a position of 0 or the identity rotation quantize differently from the game's clips.");
            reject(() => AnimationClip.Quantize(11));
            var q = AnimationClip.DequantizeRotation(AnimationClip.QuantizeRotation([0, 0, Math.Sqrt(0.5), Math.Sqrt(0.5)]));
            check(Math.Abs(q[2] - Math.Sqrt(0.5)) < 2e-3 && Math.Abs(q[3] - Math.Sqrt(0.5)) < 2e-3, $"A quarter turn about Z does not read back: {string.Join(", ", q)}");

            var bones = AnimationBones.For(["bolt", "attach_mag"]);
            check(bones.Names.SequenceEqual(["StingrayEntityRoot", "FbxAxisSystem_ConvertNode", "bolt", "attach_mag"]), "The root entries do not come first: " + string.Join(", ", bones.Names));
            var bonesBytes = AnimationBones.Write(bones);
            check(AnimationBones.Write(AnimationBones.Read(bonesBytes)).SequenceEqual(bonesBytes) && AnimationBones.Read(bonesBytes).Names.SequenceEqual(bones.Names), "Bones do not read back.");
            reject(() => AnimationBones.Read(bonesBytes[..12]));

            var one = AnimationClip.Quantize([0, 0, 0]);
            AnimationClip.Pose Rest() => new(one, AnimationClip.QuantizeRotation([0, 0, 0, 1]), AnimationClip.Quantize([1, 1, 1]));
            var clip = new AnimationClip.Clip(0.5f, [Rest(), Rest(), Rest(), Rest()],
            [
                new(AnimationClip.Channel.Position, 3, 200, AnimationClip.Quantize([0, -0.1, 0]), 0),
                new(AnimationClip.Channel.Position, 3, 500, AnimationClip.Quantize([0, -0.2, 0]), 0),
                new(AnimationClip.Channel.Rotation, 2, 500, null, AnimationClip.QuantizeRotation([0, 0, Math.Sqrt(0.5), Math.Sqrt(0.5)])),
            ], [new(0.25f, AnimationBones.Thin("mag_out"))]);
            var clipBytes = AnimationClip.Write(clip);
            var read = AnimationClip.Read(clipBytes);
            check(AnimationClip.Write(read).SequenceEqual(clipBytes) && read.Length == 0.5f && read.Rest.Count == 4 && read.Triggers.Single().Hash == AnimationBones.Thin("mag_out"),
                "A clip does not read back.");
            check(BinaryPrimitives.ReadInt32LittleEndian(clipBytes.AsSpan(0x0C)) == clipBytes.Length, "A clip's first copy does not hold the file size at +0x0C.");
            check(read.Keys.Count(k => k.Bone == 3 && k.Channel == AnimationClip.Channel.Position) == 2, "The keys of a curve do not read back.");
            reject(() => AnimationClip.Write(clip with { Rest = [Rest()] }));
            reject(() => AnimationClip.Read(clipBytes[..(clipBytes.Length / 2 - 4)]));

            var machine = new AnimationStateMachine.Machine(1,
            [
                new(0,
                [
                    new(EngineHash.Murmur64A("idle"u8), 0, [0x1234], [1f], true, false, [(AnimationBones.Thin("reload"), 0)], [new(1, 0.1f)], [], AnimationSet.Unheard, 0,
                        AnimationStateMachine.Speed(1), [], []),
                    new(EngineHash.Murmur64A("reload"u8), 0, [0x5678], [1f], false, false, [], [], [new(0.2f, AnimationBones.Thin("mag_out"), 1)], AnimationBones.Thin("reload_done"), 0.1f,
                        AnimationStateMachine.Speed(1), [], []),
                ]),
            ], new[] { AnimationSet.Unheard, AnimationBones.Thin("reload"), AnimationBones.Thin("reload_done"), AnimationBones.Thin("mag_out") }.Order().ToList(), [], [[0, 0, 1, 1]]);
            var machineBytes = AnimationStateMachine.Write(machine);
            var machineRead = AnimationStateMachine.Read(machineBytes);
            check(AnimationStateMachine.Write(machineRead).SequenceEqual(machineBytes) && machineRead.Layers[0].States[1].EmitEnd == AnimationBones.Thin("reload_done") &&
                machineRead.Masks.Single().SequenceEqual([0f, 0, 1, 1]), "A state machine does not read back.");
            reject(() => AnimationStateMachine.Write(machine with { Events = [.. machine.Events.Reverse()] }));
            reject(() => AnimationStateMachine.Read(machineBytes[..0x40]));
        });

        test("A mod's animations JSON: bones bound to the unit's joints, curves held to the end, every mistake refused by its field", () =>
        {
            var unit = JointedUnit();
            var joints = AnimationSet.UnitJoints(unit);
            check(joints.Count == 2 && joints[0].Name == AnimationBones.Thin("bolt") && joints[0].Position.SequenceEqual([0, 0.125, 0.0625]) &&
                Math.Abs(joints[1].Rotation[2] - Math.Sqrt(0.5)) < 1e-6 && Math.Abs(joints[1].Rotation[3] - Math.Sqrt(0.5)) < 1e-6,
                "The unit's joints (column-major rotations) do not read: " + string.Join(" | ", joints.Select(j => string.Join(",", j.Rotation))));
            const string json = """
                // a reload: the magazine drops and comes back, the bolt runs forward at the end
                {"bones": ["bolt", "attach_mag"],
                 "clips": {
                   "idle": {"length": 1},
                   "reload": {"length": 2, "keys": {"attach_mag": {"position": [[0.5, 0, 0, -0.2], [1.5, 0, 0, 0]]},
                                                    "bolt": {"position": [[1.8, 0, 0.05, 0.0625]]}},
                              "events": [[0.5, "mag_out"], [1.5, "mag_in"]]}},
                 "layers": [{"default": "idle", "states": {
                   "idle": {"clip": "idle", "loop": true, "on": {"reload": ["reload", 0.1]}},
                   "reload": {"clip": "reload", "end": "reload_done", "on": {"reload_done": "idle", "0x0000BEEF": "idle"}}}}]}
                """;
            var built = AnimationSet.Build(json, "content/mod/gun/gun", joints);
            check(built.Clips.Select(c => c.Clip).SequenceEqual(["idle", "reload"]), "The clips are not named as in the file.");
            var reload = AnimationClip.Read(built.Clips[1].Data);
            check(reload.Rest[2].Position.SequenceEqual(AnimationClip.Quantize([0, 0.125, 0.0625])) && reload.Rest[3].Rotation == AnimationClip.QuantizeRotation(joints[1].Rotation) &&
                reload.Rest[0].Rotation == 2149582851u, "Rest poses are not the unit's joints (identity for the root entries).");
            check(reload.Keys.Where(k => k.Bone == 2).Select(k => k.Ms).SequenceEqual([1800, 2000]) && reload.Keys.Where(k => k.Bone == 3).Select(k => k.Ms).SequenceEqual([500, 1500, 2000]),
                "Curves are not held to the clip's end: " + string.Join(", ", reload.Keys.Select(k => $"{k.Bone}@{k.Ms}")));
            check(reload.Triggers.Select(t => t.Hash).SequenceEqual([AnimationBones.Thin("mag_out"), AnimationBones.Thin("mag_in")]), "The clip's events are not sent.");
            var machine = AnimationStateMachine.Read(built.Machine);
            var states = machine.Layers.Single().States;
            check(states[0].Clips.Single() == EngineHash.Murmur64A("content/mod/gun/gun/animation/idle"u8) && states[0].Loop && states[0].EmitEnd == AnimationSet.Unheard &&
                states[0].Links.Single() is { Target: 1, BlendTime: 0.1f } && states[1].EmitEnd == AnimationBones.Thin("reload_done") &&
                states[1].Events.Select(e => e.Event).Order().SequenceEqual(new[] { 0xBEEFu, AnimationBones.Thin("reload_done") }.Order()) && states[1].Links.Count == 1,
                "The state machine does not play the clips or link the states.");
            check(machine.Events.SequenceEqual(machine.Events.Order()) && machine.Events.Contains(AnimationBones.Thin("reload")), "The machine's events are not all listed, sorted.");
            check(AnimationBones.Read(built.Bones).Names.Count == 4, "The bones resource does not list the root entries and the moving joints.");
            check(AnimationSet.Named(unit, built.Bones).Select(j => j.Name).SequenceEqual(["bolt", "attach_mag"]) && AnimationSet.Named(unit, null).All(j => j.Name == null),
                "A unit's joints are not named from its bones resource.");

            void Refused(string from, string to, string reason)
            {
                var bad = json.Replace(from, to);
                check(bad != json, "The refusal case does not change the file: " + from);
                try { AnimationSet.Build(bad, "content/mod/gun/gun", joints); }
                catch (InvalidDataException error) { check(error.Message.Contains(reason), $"Refused for another reason: {error.Message}"); return; }
                throw new Exception("Accepted: " + to);
            }
            Refused("\"bones\": [\"bolt\", \"attach_mag\"]", "\"bones\": [\"bolt\", \"attach_mag\", \"stock\"]", "stock, which is not a joint of the unit");
            Refused("\"bones\": [\"bolt\", \"attach_mag\"]", "\"bones\": [\"bolt\", \"bolt\"]", "each joint once");
            Refused("[[0.5, 0, 0, -0.2]", "[[0, 0, 0, -0.2]", "the rest pose is the key at 0");
            Refused("[1.5, 0, 0, 0]]", "[0.4, 0, 0, 0]]", "time order");
            Refused("[1.5, 0, 0, 0]]", "[2.5, 0, 0, 0]]", "within the clip");
            Refused("[1.5, 0, 0, 0]]", "[1.5, 0, 0]]", "each key is [time, 3 values]");
            Refused("\"bolt\": {\"position\"", "\"stock\": {\"position\"", "keys names stock, which is not in bones");
            Refused("\"clip\": \"reload\"", "\"clip\": \"inspect\"", "clip inspect is not in clips");
            Refused("\"reload_done\": \"idle\"", "\"reload_done\": \"walk\"", "walk is not a state of this layer");
            Refused("\"loop\": true", "\"loop\": true, \"colour\": 1", "colour is not a field here");
            Refused("\"default\": \"idle\"", "\"default\": \"run\"", "default names one of its states");
            Refused("\"0x0000BEEF\"", "\"0xBEEF\"", "0x<8 hex digits>");
            Refused("[1.5, \"mag_in\"]", "[2.5, \"mag_in\"]", "outside the clip");
            Refused("\"length\": 1}", "\"length\": 0}", "length is the clip's seconds");
            Refused("[\"reload\", 0.1]", "[\"reload\", 11]", "the blend is 0 to 10 seconds");
            try { AnimationSet.Build(json.Replace("\"attach_mag\"]", "\"attach_mag\"], \"rest\": {\"stock\": {}}"), "content/mod/gun/gun", joints); throw new Exception("Accepted a rest for a bone not listed."); }
            catch (InvalidDataException error) { check(error.Message.Contains("rest names stock"), "Refused for another reason: " + error.Message); }

            // Without the unit's joints, every moving bone needs its rest given.
            try { AnimationSet.Build(json, "content/mod/gun/gun"); throw new Exception("Built without rest poses."); }
            catch (InvalidDataException error) { check(error.Message.Contains("rest has no transform for bolt"), "Refused for another reason: " + error.Message); }
            var withRest = AnimationSet.Build(json.Replace("\"attach_mag\"]", "\"attach_mag\"], \"rest\": {\"bolt\": {\"position\": [0, 0.125, 0.0625]}, \"attach_mag\": {}}"), "content/mod/gun/gun");
            check(AnimationClip.Read(withRest.Clips[1].Data).Rest[2].Position.SequenceEqual(AnimationClip.Quantize([0, 0.125, 0.0625])), "A given rest pose is not used.");
        });

        test("A data spec's animations build for a unit copy: its bones, state machine and clips under its name, the unit pointed at them", () =>
        {
            var game = Path.Combine(root, "animations-game");
            WriteGameData(game);
            var mod = Directory.CreateDirectory(Path.Combine(root, "animations-mod")).FullName;
            Directory.CreateDirectory(Path.Combine(mod, "animations"));
            File.WriteAllText(Path.Combine(mod, "animations", "gun.json"), """
                {"bones": ["attach_mag"], "clips": {"idle": {"length": 1}, "reload": {"length": 2, "keys": {"attach_mag": {"position": [[1, 0, 0, -0.2]]}}}},
                 "layers": [{"default": "idle", "states": {"idle": {"clip": "idle", "loop": true, "on": {"reload": "reload"}}, "reload": {"clip": "reload", "end": "done", "on": {"done": "idle"}}}}]}
                """);
            DataSpec Spec(string resources)
            {
                File.WriteAllText(Path.Combine(mod, DataSpecs.FileName), $$"""{"format":1,"patches":[{"archives":["1111111111111111"],"resources":[{{resources}}]}]}""");
                return DataSpecs.Load(mod)!;
            }
            const string copy = """{"type":"unit","copy":"0x6666","name":"test/mod/gun"}""";
            const string animations = """{"animations":"animations/gun.json","unit":"test/mod/gun"}""";
            var spec = Spec(copy + "," + animations);
            check(spec.Inputs.Contains("animations/gun.json") && spec.Patches[0].Resources[1] is AnimationsResource { File: "animations/gun.json", Unit: "test/mod/gun" },
                "The animations and their file are not part of the spec (and of its cache key).");
            foreach (var (bad, why) in new[] { ("""{"animations":"../gun.json","unit":"test/mod/gun"}""", "a .json file in the mod folder"),
                ("""{"animations":"animations/none.json","unit":"test/mod/gun"}""", "is missing"), ("""{"animations":"animations/gun.json"}""", "unit"),
                ("""{"animations":"animations/gun.json","unit":"test/mod/gun","speed":2}""", "unknown field speed") })
            {
                try { Spec(copy + "," + bad); throw new Exception("Accepted: " + bad); }
                catch (InvalidDataException error) { check(error.Message.Contains(why), "Refused for another reason: " + error.Message); }
            }

            using var gameReader = new GameDataReader(game);
            var output = Path.Combine(root, "animations-out");
            ModDataBuilder.Build(spec, mod, gameReader, output);
            var built = ResourceArchive.Read(File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0")),
                File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0.gpu_resources")), []);
            var name = EngineHash.Murmur64A("test/mod/gun"u8);
            var unit = built[new(ResourceTypes.Unit, name)].Main;
            check(BinaryPrimitives.ReadUInt64LittleEndian(unit.AsSpan(0x08)) == name && BinaryPrimitives.ReadUInt64LittleEndian(unit.AsSpan(0x20)) == name &&
                unit.AsSpan(0x28).SequenceEqual(JointedUnit().AsSpan(0x28)), "The unit copy does not name its own bones and state machine, or more of it changed.");
            check(built.ContainsKey(new(ResourceTypes.Bones, name)) && built.ContainsKey(new(ResourceTypes.StateMachine, name)) &&
                built.ContainsKey(new(ResourceTypes.Animation, EngineHash.Murmur64A("test/mod/gun/animation/idle"u8))) &&
                built.ContainsKey(new(ResourceTypes.Animation, EngineHash.Murmur64A("test/mod/gun/animation/reload"u8))), "The animation resources are missing: " +
                string.Join(", ", built.Keys.Select(k => ResourceTypes.Describe(k.Type))));
            var reload = AnimationClip.Read(built[new(ResourceTypes.Animation, EngineHash.Murmur64A("test/mod/gun/animation/reload"u8))].Main);
            check(reload.Rest[2].Rotation == AnimationClip.QuantizeRotation(AnimationSet.UnitJoints(JointedUnit())[1].Rotation), "The clips' rest poses are not the copied unit's joints.");

            // animations for a unit not copied in that patch, or a file with a mistake, are refused by the resource
            try { ModDataBuilder.Build(Spec(animations), mod, gameReader, output + "2"); throw new Exception("Built animations for no unit."); }
            catch (InvalidDataException error) { check(error.Message.Contains("not a unit copy in this patch"), "Refused for another reason: " + error.Message); }
            File.WriteAllText(Path.Combine(mod, "animations", "gun.json"), """{"bones": ["stock"], "clips": {"idle": {"length": 1}}, "layers": [{"default": "idle", "states": {"idle": {"clip": "idle"}}}]}""");
            try { ModDataBuilder.Build(Spec(copy + "," + animations), mod, gameReader, output + "3"); throw new Exception("Built a bone the unit lacks."); }
            catch (InvalidDataException error) { check(error.Message.Contains("animations/gun.json") && error.Message.Contains("stock"), "The mistake is not named: " + error.Message); }
        });

        test("A mod's own model: glTF nodes become joints turned Z-up, meshes rigid on their nodes, LODs and shadow casters by name", () =>
        {
            var nodes = Gltf.Read(Glb([
                new("root", -1, [0, 0, 0], []),
                new("bolt", 0, [0, 0.3, 0.1], []),
                new("body", 0, [0, 0, 0], [("Body", [-0.02, -0.2, 0], [0.02, 0.3, 0.1]), ("Grip", [-0.01, -0.1, -0.08], [0.01, -0.05, 0])]),
                new("handle", 1, [0, 0.3, 0.1], [("Body", [0.02, 0.28, 0.09], [0.03, 0.31, 0.11])]),
                new("body_lod1", 0, [0, 0, 0], [("Body", [-0.02, -0.2, -0.08], [0.02, 0.3, 0.1])]),
            ]), _ => throw new Exception("no external buffers"));
            check(nodes.Select(n => n.Name).SequenceEqual(["root", "bolt", "handle", "body", "body_lod1"]) && nodes[2].Parent == 1, "The node tree is not read parents first: " + string.Join(", ", nodes.Select(n => $"{n.Name}<{n.Parent}")));
            var model = ModelUnit.Build(nodes, new Dictionary<string, ulong> { ["Body"] = 0x1111, ["Grip"] = 0x2222 }, null);
            check(model.Joints[0].Name == ModelUnit.Root && model.Joints.Select(j => j.Name).Skip(1).SequenceEqual(nodes.Select(n => n.Name)) && model.Joints[2].Parent == 1,
                "Every node is not a joint under the root.");
            check(model.Joints[2].Translation.Zip(new[] { 0, 0.3, 0.1 }).All(p => Math.Abs(p.First - p.Second) < 1e-6), "A node's position is not turned to Z-up: " + string.Join(", ", model.Joints[2].Translation));
            check(model.Meshes.Select(m => (m.Name, m.Lod, m.Shadow)).SequenceEqual([("lod0", 0, false), ("lod0_shadow", 0, true), ("lod1", 1, false)]),
                "LODs and shadow casters are not named: " + string.Join(", ", model.Meshes.Select(m => m.Name)));
            var lod0 = model.Meshes[0];
            var body = lod0.Parts.Single(p => p.Material == "Body");
            check(body.Vertices.Select(v => v.Joint).Distinct().Order().SequenceEqual([3, 4]) && lod0.Parts.Single(p => p.Material == "Grip").Vertices.All(v => v.Joint == 4),
                "Vertices are not rigid on their own nodes (the handle on its node under the bolt).");
            check(body.Vertices.Where(v => v.Joint == 3).All(v => v.Position[0] >= 0.02 - 1e-6 && Math.Abs(v.Position[1] - 0.295) < 0.016 && Math.Abs(v.Position[2] - 0.1) < 0.011),
                "The handle's vertices are not in the unit's space (Z-up, under the bolt).");
            check(model.Materials.Count == 2 && model.LodSizes.SequenceEqual(UnitWriter.WeaponLodSizes[..2]), "The materials or LOD sizes are not the model's.");

            var (main, gpu) = UnitWriter.Write(model);
            uint U(int at) => BinaryPrimitives.ReadUInt32LittleEndian(main.AsSpan(at));
            check(U(0x28) == 2 && U(0x2C) == 0xA4CD36 && U(0x80) == 0 && U(0x3C) == 0x80 && U(0x38) == 0x90, "The header is not a weapon unit's.");
            var joints = (int)U(0x34);
            check(U(joints) == 6 && U(joints + 16 + 132 * 6) == EngineHash.Id32(ModelUnit.Root) && U((int)U(0x64)) == 3 && U((int)U(0x60)) == 3 && U((int)U(0x5C)) == 2,
                "The unit does not hold its 6 joints, 3 meshes and 2 vertex layouts.");
            // the handle joint's world matrix (stored transposed) is its position; its inverse bind in mesh 0's skeleton map undoes it
            var handleWorld = joints + 16 + 64 * 6 + 64 * 3;
            check(Math.Abs(BitConverter.ToSingle(main, handleWorld + 52) - 0.3) < 1e-6 && Math.Abs(BitConverter.ToSingle(main, handleWorld + 56) - 0.1) < 1e-6,
                "The handle's world position is not stored.");
            var lods = (int)U(0x30);
            check(U(lods) == 1 && U(lods + 8) == 3 && U(lods + 24) == 2, "The LOD group does not list the model's 2 LODs.");
            var layout = (int)U(0x5C) + (int)U((int)U(0x5C) + 4);
            check(U(layout) == 0x0AFFFFFF && U(layout + 356) == 36 && U(layout + 420) == U(layout + 352) * 36 && gpu.Length >= U(layout + 428) + U(layout + 424),
                "The render layout's vertices are not 36 bytes each or overrun the GPU part.");

            // a slots edit: the table stays sorted with each material beside its id, and every mesh names the new id
            uint bodySlot = EngineHash.Id32("Body"), grip = EngineHash.Id32("Grip"), paintable = EngineHash.Id32("m_weapon");
            var renamed = UnitSlots.Rename(main, new Dictionary<uint, uint> { [bodySlot] = paintable });
            uint R(int at) => BinaryPrimitives.ReadUInt32LittleEndian(renamed.AsSpan(at));
            var slotTable = (int)R(0x70);
            var slotIds = new[] { R(slotTable + 4), R(slotTable + 8) };
            check(slotIds.SequenceEqual(new[] { paintable, grip }.Order()) && BitConverter.ToUInt64(renamed, slotTable + 12 + 8 * Array.IndexOf(slotIds, paintable)) == 0x1111,
                "The renamed slot is not sorted in with its own material.");
            check(renamed.Length == main.Length && !Enumerable.Range(0, renamed.Length / 4).Any(k => R(4 * k) == bodySlot) &&
                Enumerable.Range(0, main.Length / 4).Count(k => U(4 * k) == bodySlot) == Enumerable.Range(0, renamed.Length / 4).Count(k => R(4 * k) == paintable),
                "A mesh still names the old slot.");
            reject(() => UnitSlots.Rename(main, new Dictionary<uint, uint> { [bodySlot] = grip }));
            reject(() => UnitSlots.Rename(main, new Dictionary<uint, uint> { [paintable] = bodySlot }));

            foreach (var (bad, why) in new (Func<UnitWriter.Model>, string)[] {
                (() => ModelUnit.Build(nodes, new Dictionary<string, ulong> { ["Body"] = 1 }, null), "no resource for the model's Grip"),
                (() => ModelUnit.Build(nodes, new Dictionary<string, ulong> { ["Body"] = 1, ["Grip"] = 2 }, [0.5, 0.9]), "smaller than the one before"),
                (() => ModelUnit.Build([.. nodes.Where(n => n.Name != "body" && n.Name != "handle")], new Dictionary<string, ulong> { ["Body"] = 1 }, null), "no meshes for LOD 0") })
            {
                try { UnitWriter.Write(bad()); throw new Exception("Accepted: " + why); }
                catch (InvalidDataException error) { check(error.Message.Contains(why), "Refused for another reason: " + error.Message); }
            }
            reject(() => Gltf.Read("{\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"mode\":1}]}]}"u8.ToArray(), _ => []));

            // a game unit's animations fit only joints at the animated unit's rest pose: its clips hold whole transforms
            var baseUnit = UnitWriter.Write(model with { Joints = [.. model.Joints.Select(j => j.Name == "bolt" ? j with { Translation = [0, 0.25, 0.1] } : j)] }).Main;
            var bones = new byte[8 + 4 * 3];
            BinaryPrimitives.WriteUInt32LittleEndian(bones, 3);
            foreach (var (name, k) in new[] { ("StingrayEntityRoot", 0), ("FbxAxisSystem_ConvertNode", 1), ("bolt", 2) }) BinaryPrimitives.WriteUInt32LittleEndian(bones.AsSpan(8 + 4 * k), EngineHash.Id32(name));
            ModelUnit.CheckAnimations(model, main, bones);
            try { ModelUnit.CheckAnimations(model, baseUnit, bones); throw new Exception("Accepted a bolt at another rest pose."); }
            catch (InvalidDataException error) { check(error.Message.Contains("joint bolt's rest pose"), "Refused for another reason: " + error.Message); }
        });

        test("A skinned glTF mesh bends: vertices weighted on up to four joints, written as half4 weights", () =>
        {
            double[] none = [0, 0, 0], turn = [0, 0, 0, 1], one = [1, 1, 1];
            // joints 0.5 m apart along glTF's Y; the strip's middle vertex is shared half and half, a stray 1/1000 is dropped
            double[] Bind(double y) => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -y, 0, 1];
            var strip = new Gltf.Primitive("Belt", [[0, 0, 0], [0, 0.25, 0], [0, 0.5, 0], [0.1, 0.25, 0]], [[0, 0, 1], [0, 0, 1], [0, 0, 1], [0, 0, 1]], [[[0, 0], [0, 0.5], [0, 1], [1, 0.5]]],
                [[0, 0, 0, 0], [0, 1, 0, 0], [1, 0, 0, 0], [0, 1, 2, 0]], [[1, 0, 0, 0], [0.5, 0.5, 0, 0], [1, 0, 0, 0], [0.249, 0.75, 0.001, 0]], [0, 1, 3, 1, 2, 3]);
            Gltf.Node[] nodes = [
                new("a", -1, none, turn, one, [], null),
                new("b", 0, [0, 0.5, 0], turn, one, [], null),
                new("c", 1, [0, 0.5, 0], turn, one, [], null),
                new("belt", -1, none, turn, one, [strip], new([0, 1, 2], [Bind(0), Bind(0.5), Bind(1)])),
            ];
            var model = ModelUnit.Build(nodes, new Dictionary<string, ulong> { ["Belt"] = 0x3333 }, null);
            var v = model.Meshes[0].Parts[0].Vertices;
            check(v[0].Weights == null && v[0].Joint == 1 && v[2].Weights == null && v[2].Joint == 2, "A vertex on one joint is not rigid on it.");
            check(v[1].Influences.Count == 2 && v[1].Influences.All(i => Math.Abs(i.Weight - 0.5) < 1e-9), "The shared vertex is not half and half.");
            check(v[3].Influences.Count == 2 && v[3].Joint == 2 && Math.Abs(v[3].Influences[0].Weight - 0.75 / 0.999) < 1e-9, "A tiny weight is not dropped, or the rest not scaled to 1.");
            check(Math.Abs(v[1].Position[2] - 0.25) < 1e-9 && Math.Abs(v[1].Position[1]) < 1e-9, "The vertex is not at its bind pose, turned Z-up.");
            var unweighted = strip with { Weights = [[1, 0, 0, 0], [0, 0, 0, 0], [1, 0, 0, 0], [0.249, 0.75, 0.001, 0]] };
            var loose = ModelUnit.Build([.. nodes[..3], nodes[3] with { Primitives = [unweighted] }], new Dictionary<string, ulong> { ["Belt"] = 0x3333 }, null).Meshes[0].Parts[0].Vertices[1];
            check(loose.Weights == null && loose.Joint == 1, "A skinned vertex with no weight is not rigid on its first slot's joint.");

            var (main, gpu) = UnitWriter.Write(model);
            uint U(int at) => BinaryPrimitives.ReadUInt32LittleEndian(main.AsSpan(at));
            var layout = (int)U(0x5C) + (int)U((int)U(0x5C) + 4);
            check(U(layout + 356) == 40 && U(layout + 8 + 20 * 5) == 7 && U(layout + 12 + 20 * 5) == 35, "The render layout does not hold half4 weights in 40-byte vertices.");
            var shadow = (int)U(0x5C) + (int)U((int)U(0x5C) + 8);
            check(U(shadow + 356) == 32 && U(shadow + 12 + 20 * 3) == 35, "The shadow layout does not bend with the mesh.");
            var second = (int)U(layout + 416) + 40;
            var weights = Enumerable.Range(0, 4).Select(k => (double)BitConverter.ToHalf(gpu, second + 28 + 2 * k)).ToArray();
            check(weights.SequenceEqual([0.5, 0.5, 0, 0]) && gpu[second + 36] != gpu[second + 37], "The shared vertex's weights or joint indices are not written.");

            var rigid = UnitWriter.Write(ModelUnit.Build([.. nodes[..3], nodes[3] with { Skin = null }], new Dictionary<string, ulong> { ["Belt"] = 0x3333 }, null)).Main;
            uint R(int at) => BinaryPrimitives.ReadUInt32LittleEndian(rigid.AsSpan(at));
            check(R((int)R(0x5C) + (int)R((int)R(0x5C) + 4) + 356) == 36, "A model without weights changed its layout.");
            reject(() => UnitWriter.Write(model with { Meshes = [model.Meshes[0] with { Parts = [model.Meshes[0].Parts[0] with { Vertices = [.. v.Select(x => x with { Weights = [(1, 0.5), (2, 0.4)] })] }] }] }));
        });

        test("A data spec's model builds a unit of the mod's own, with the physics of the game unit it names", () =>
        {
            var game = Path.Combine(root, "model-game");
            WriteGameData(game);
            var mod = Directory.CreateDirectory(Path.Combine(root, "model-mod")).FullName;
            Directory.CreateDirectory(Path.Combine(mod, "models"));
            File.WriteAllBytes(Path.Combine(mod, "models", "gun.glb"), Glb([new("body", -1, [0, 0, 0], [("Body", [-0.02, -0.2, 0], [0.02, 0.3, 0.1])])]));
            DataSpec Spec(string resource)
            {
                File.WriteAllText(Path.Combine(mod, DataSpecs.FileName), $$"""{"format":1,"patches":[{"archives":["1111111111111111"],"resources":[{{resource}}]}]}""");
                return DataSpecs.Load(mod)!;
            }
            const string model = """{"model":"models/gun.glb","name":"test/mod/gun","materials":{"Body":"0x1111"},"physics":"0x3333"}""";
            var spec = Spec(model);
            check(spec.Inputs.SequenceEqual(["models/gun.glb"]) && spec.Patches[0].Resources[0] is ModelResource { Name: "test/mod/gun", Physics: 0x3333, LodSizes: null } m && m.Materials["Body"] == 0x1111,
                "The model and its file are not part of the spec.");
            check(DataSpecs.Unchecked(spec) == null, "A model is not content HellForge checks itself.");
            foreach (var (bad, why) in new[] { ("""{"model":"../gun.glb","name":"test/mod/gun","materials":{"Body":"0x1"}}""", "a .glb or .gltf file in the mod folder"),
                ("""{"model":"models/none.glb","name":"test/mod/gun","materials":{"Body":"0x1"}}""", "is missing"),
                ("""{"model":"models/gun.glb","name":"test/mod/gun","materials":{}}""", "names a material resource"),
                ("""{"model":"models/gun.glb","name":"test/mod/gun","materials":{"Body":"0x1"},"lods":[0]}""", "share of the screen"),
                ("""{"model":"models/gun.glb","name":"test/mod/gun","materials":{"Body":"0x1"},"colour":1}""", "unknown field colour") })
            {
                try { Spec(bad); throw new Exception("Accepted: " + bad); }
                catch (InvalidDataException error) { check(error.Message.Contains(why), "Refused for another reason: " + error.Message); }
            }

            using var gameReader = new GameDataReader(game);
            var output = Path.Combine(root, "model-out");
            ModDataBuilder.Build(spec, mod, gameReader, output);
            var built = ResourceArchive.Read(File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0")),
                File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0.gpu_resources")), []);
            var name = EngineHash.Murmur64A("test/mod/gun"u8);
            var unit = built[new(ResourceTypes.Unit, name)];
            check(BitConverter.ToUInt32(unit.Main, 0x2C) == 0xA4CD36 && unit.Gpu.Length > 0 && BitConverter.ToUInt64(unit.Main, (int)BitConverter.ToUInt32(unit.Main, 0x70) + 8) == 0x1111,
                "The model's unit is not written with its material.");
            check(BinaryPrimitives.ReadUInt64LittleEndian(built[new(ResourceTypes.Physics, name)].Main.AsSpan(0x08)) == name, "The named physics is not the model's.");

            try { ModDataBuilder.Build(Spec(model.Replace("\"Body\":\"0x1111\"", "\"Grip\":\"0x1111\"")), mod, gameReader, output + "2"); throw new Exception("Built without the material."); }
            catch (InvalidDataException error) { check(error.Message.Contains("models/gun.glb") && error.Message.Contains("Body"), "The mistake is not named: " + error.Message); }
            try { ModDataBuilder.Build(Spec(model.Replace("0x3333", "0x4444")), mod, gameReader, output + "3"); throw new Exception("Built without physics."); }
            catch (InvalidDataException error) { check(error.Message.Contains("has no physics"), "Refused for another reason: " + error.Message); }
        });

        test("Textures build from PNGs in the game's unstreamed form: every format's mip chain, array layers, the category", () =>
        {
            var pixels = new byte[8 * 8 * 4];
            for (var i = 0; i < pixels.Length; i++) pixels[i] = (byte)(i % 4 == 3 ? 255 : (i * 37) % 251);
            var png = Png(pixels, 8);
            uint U32(byte[] b, int at) => BinaryPrimitives.ReadUInt32LittleEndian(b.AsSpan(at));
            var rgba = TextureImage.Build([png], "rgba8", TextureImage.Category("normal"));
            check(U32(rgba.Main, 0) == 0xC322A444 && U32(rgba.Main, 8) == 0xFFFFFFFF && U32(rgba.Main, 0xC4 + 16) == 32 && U32(rgba.Main, 0xC4 + 24) == 4 &&
                U32(rgba.Main, 0xC4 + 124) == 28 && U32(rgba.Main, 0xC4 + 136) == 1 && rgba.Main.Length == 340 && rgba.Stream.Length == 0,
                "The RGBA8 header is not the game's unstreamed one (category, -1, pitch, 4 mips, format 28, one layer).");
            var mean = (pixels[0] + pixels[4] + pixels[32] + pixels[36] + 2) / 4;
            check(rgba.Gpu.Length == 4 * (64 + 16 + 4 + 1) && rgba.Gpu.AsSpan(0, 256).SequenceEqual(pixels) && rgba.Gpu[256] == mean,
                "The RGBA8 chain is not the pixels, then box-filtered levels.");
            foreach (var (format, dxgi, block) in new[] { ("bc1", 71, 8), ("bc3", 77, 16), ("bc4", 80, 8), ("bc5", 83, 16), ("bc7", 98, 16) })
            {
                var t = TextureImage.Build([png], format);
                check(U32(t.Main, 0) == 0 && U32(t.Main, 0xC4 + 124) == dxgi && U32(t.Main, 0xC4 + 16) == 0 && t.Gpu.Length == (4 + 1 + 1 + 1) * block, $"{format}: wrong format or chain size.");
            }
            var array = TextureImage.Build([png, png], "bc3");
            check(U32(array.Main, 0xC4 + 136) == 2 && array.Gpu.Length == 2 * 7 * 16 && array.Gpu.AsSpan(0, 112).SequenceEqual(array.Gpu.AsSpan(112)),
                "An array texture is not its layers' chains one after another.");
            var dot = TextureImage.Build([Png([1, 2, 3, 4], 1)], "rgba8");
            check(U32(dot.Main, 0xC4 + 4) == 0x1007 && U32(dot.Main, 0xC4 + 104) == 0x1000 && dot.Gpu.SequenceEqual(new byte[] { 1, 2, 3, 4 }), "A single level keeps the mip flags.");
            check(TextureImage.MipCount(23, 8) == 5, "The game's 23 x 8 lookups have 5 levels.");
            reject(() => TextureImage.Build([png], "bc6h"));
            var smooth = new byte[16 * 16 * 4];
            for (var i = 0; i < smooth.Length; i += 4) (smooth[i], smooth[i + 1], smooth[i + 2], smooth[i + 3]) = ((byte)(i / 4 % 16 * 16), (byte)(40 + i / 4 % 16 * 8), 200, (byte)(255 - i / 4 % 16 * 8));
            var bc7 = Bc7.Level(16, 16, smooth);
            var worst = 0;
            for (var b = 0; b < 16; b++)
            {
                var decoded = Bc7.DecodeMode6(bc7.AsSpan(16 * b, 16));
                for (var k = 0; k < 16; k++)
                    for (var c = 0; c < 4; c++)
                        worst = Math.Max(worst, Math.Abs(decoded[4 * k + c] - smooth[4 * ((b / 4 * 4 + k / 4) * 16 + b % 4 * 4 + k % 4) + c]));
            }
            check(worst <= 3, $"BC7 mode 6 decodes a gradient along one line {worst} levels off (at most 3 expected).");
            var flat = new int[64];
            for (var k = 0; k < 16; k++) (flat[4 * k], flat[4 * k + 1], flat[4 * k + 2], flat[4 * k + 3]) = (77, 128, 3, 250);
            var one = new byte[16];
            Bc7.EncodeBlock(flat, one);
            var back = Bc7.DecodeMode6(one);
            check(back.Select((v, i) => Math.Abs(v - flat[i])).Max() <= 1, "BC7 mode 6 does not keep a flat block within one level.");
            reject(() => TextureImage.Build([png, Png(new byte[4 * 4 * 4], 4)], "rgba8"));

            var material = Material(0x2222);
            ResourceEdits.SetMaterialTextures(material, new Dictionary<uint, ulong> { [0xAAAA] = 0xBEEF });
            check(BinaryPrimitives.ReadUInt64LittleEndian(material.AsSpan(0x8C)) == 0xBEEF, "The slot's texture was not replaced.");
            reject(() => ResourceEdits.SetMaterialTextures(Material(0x2222), new Dictionary<uint, ulong> { [0x1234] = 1 }));
        });

        test("A data spec's textures build from the mod's PNGs, and a material copy names them by slot", () =>
        {
            var game = Path.Combine(root, "texture-game");
            WriteGameData(game);
            var mod = Directory.CreateDirectory(Path.Combine(root, "texture-mod")).FullName;
            Directory.CreateDirectory(Path.Combine(mod, "textures"));
            File.WriteAllBytes(Path.Combine(mod, "textures", "a.png"), Png(new byte[16 * 16 * 4], 16));
            File.WriteAllBytes(Path.Combine(mod, "textures", "b.png"), Png(new byte[16 * 16 * 4], 16));
            DataSpec Spec(string resources)
            {
                File.WriteAllText(Path.Combine(mod, DataSpecs.FileName), $$"""{"format":1,"patches":[{"archives":["1111111111111111"],"resources":[{{resources}}]}]}""");
                return DataSpecs.Load(mod)!;
            }
            const string texture = """{"texture":["textures/a.png","textures/b.png"],"name":"test/mod/masks","format":"rgba8","category":"0x12345678"}""";
            const string material = """{"type":"material","copy":"0x1111","name":"test/mod/material","textures":{"0xAAAA":"test/mod/masks"}}""";
            var spec = Spec(texture + "," + material);
            check(spec.Inputs.Contains("textures/a.png") && spec.Inputs.Contains("textures/b.png") && DataSpecs.Unchecked(spec) == null &&
                spec.Patches[0].Resources[0] is TextureResource { Format: "rgba8", Category: 0x12345678 } && spec.Patches[0].Resources[1] is CopyResource { Textures.Count: 1 },
                "The texture, its PNGs or the material's textures are not part of the spec, or the spec is not checked.");
            check(DataSpecs.Unchecked(Spec("""{"type":"unit","copy":"0x3333","name":"test/mod/u","textures":{"base_data":"0x1"}}""")) is { } why && why.Contains("as another type"),
                "Textures on a unit copy count as checked.");
            foreach (var (bad, reason) in new[] { ("""{"texture":"textures/a.png","name":"test/mod/t"}""", "format"),
                ("""{"texture":"textures/a.png","name":"test/mod/t","format":"bc6h"}""", "format is rgba8"),
                ("""{"texture":"../a.png","name":"test/mod/t","format":"bc1"}""", "a .png file in the mod folder"),
                ("""{"texture":"textures/none.png","name":"test/mod/t","format":"bc1"}""", "is missing"),
                ("""{"type":"material","copy":"0x1111","name":"test/mod/m","textures":{}}""", "textures is empty") })
            {
                try { Spec(bad); throw new Exception("Accepted: " + bad); }
                catch (InvalidDataException error) { check(error.Message.Contains(reason), "Refused for another reason: " + error.Message); }
            }

            using var gameReader = new GameDataReader(game);
            var output = Path.Combine(root, "texture-out");
            ModDataBuilder.Build(spec, mod, gameReader, output);
            var built = ResourceArchive.Read(File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0")),
                File.ReadAllBytes(Path.Combine(output, "1111111111111111.patch_0.gpu_resources")), []);
            var masks = built[new(ResourceTypes.Texture, EngineHash.Murmur64A("test/mod/masks"u8))];
            check(BinaryPrimitives.ReadUInt32LittleEndian(masks.Main) == 0x12345678 && BinaryPrimitives.ReadUInt32LittleEndian(masks.Main.AsSpan(0xC4 + 136)) == 2 &&
                masks.Gpu.Length == 2 * 4 * (256 + 64 + 16 + 4 + 1), "The texture is not the two PNGs as layers.");
            check(BinaryPrimitives.ReadUInt64LittleEndian(built[new(ResourceTypes.Material, EngineHash.Murmur64A("test/mod/material"u8))].Main.AsSpan(0x8C)) == EngineHash.Murmur64A("test/mod/masks"u8),
                "The material copy does not name the texture in its slot.");
            File.WriteAllBytes(Path.Combine(mod, "textures", "b.png"), Png(new byte[8 * 8 * 4], 8));
            try { ModDataBuilder.Build(spec, mod, gameReader, output + "2"); throw new Exception("Built layers of different sizes."); }
            catch (InvalidDataException error) { check(error.Message.Contains("resources[0]") && error.Message.Contains("same size"), "The texture is not named: " + error.Message); }
        });

        test("A data spec's package builds as a whole archive of its own id, is staged under it, and the loader plan names it", () =>
        {
            var install = new InstallLayout(Path.Combine(root, "mod-package-install"));
            install.Create("12345");
            var gameData = Path.Combine(install.Game, "data");
            WriteGameData(gameData);
            var mods = Path.Combine(install.Root, "mods");
            var folder = Path.Combine(mods, "package-mod");
            Directory.CreateDirectory(folder);
            File.WriteAllText(Path.Combine(folder, ModCatalog.ManifestName), """{"format":1,"id":"test.package","name":"Package","version":"1"}""");
            void Spec(string patches) => File.WriteAllText(Path.Combine(folder, DataSpecs.FileName), $$"""{"format":1,"patches":[{{patches}}]}""");
            const string material = """{"type":"material","copy":"0x1111","name":"test/mod/package_material"}""";
            foreach (var (bad, reason) in new[] {
                ("""{"archives":["1111111111111111"],"package":"test/mod/pkg","resources":[""" + material + "]}", "exactly one of archives or package"),
                ("""{"package":"test/mod/pkg","load":"later","resources":[""" + material + "]}", "load is session or request"),
                ("""{"archives":["1111111111111111"],"load":"session","resources":[""" + material + "]}", "load is for a package"),
                ("""{"package":"pkg","resources":[""" + material + "]}", "the mod's own package path"),
                ("""{"package":"test/mod/pkg","resources":[""" + material + """]},{"package":"test/mod/pkg","resources":[{"type":"texture","include":["0x2222"]}]}""", "named by two patches") })
            {
                Spec(bad);
                try { DataSpecs.Load(folder); throw new Exception("Accepted: " + bad); }
                catch (InvalidDataException error) { check(error.Message.Contains(reason), "Refused for another reason: " + error.Message); }
            }
            // the game packages a spec patches are named to the loader too (its code may need them resident), once each
            Spec("""{"archives":["49fd919a67a5db66"],"resources":[""" + material + """]},{"archives":["49fd919a67a5db66","dbd9381f9ea9788f"],"resources":[{"type":"texture","include":["0x2222"]}]}""");
            var patched = ModCatalog.Load(mods).Mods.Single();
            check(patched.PatchedArchives.SequenceEqual([0x49fd919a67a5db66ul, 0xdbd9381f9ea9788ful]), "The patched archives are not read once each.");
            var patchedPlan = ModLoaderPlan.Text([patched with { Packages = [new("test/mod/pkg", 1, true)] }], Path.Combine(root, "package-archives"), EntityProfile.Current, "25480438");
            check(patchedPlan.Contains("archive\ttest.package\t49fd919a67a5db66\n") && patchedPlan.Contains("archive\ttest.package\tdbd9381f9ea9788f\n"),
                "The plan does not name the patched archives: " + patchedPlan);
            Spec("""{"package":"test/mod/pkg","resources":[""" + material + """]},{"package":"test/mod/later","load":"request","resources":[{"type":"texture","include":["0x2222"]}]}""");
            var id = EngineHash.Murmur64A("test/mod/pkg"u8).ToString("x16");
            var later = EngineHash.Murmur64A("test/mod/later"u8).ToString("x16");
            var (loaded, problems) = ModCatalog.Load(mods);
            var mod = loaded.Single();
            check(problems.Count == 0 && mod.Packages.Count == 2 && mod.Packages[0].Session && !mod.Packages[1].Session && mod.NeedsLoader,
                "The mod's packages are not read, or do not need the loader: " + string.Join(" | ", problems));
            var plan = ModLoaderPlan.Text(loaded, Path.Combine(root, "package-session"), EntityProfile.Current, "25480438");
            check(plan.Contains($"package\ttest.package\t{id}\tsession\n") && plan.Contains($"package\ttest.package\t{later}\trequest\n"), "The plan does not name the packages: " + plan);
            check(LiveModPlan.Why(mod) is { } why && why.Contains("packages"), "A mod with packages of its own may change while the game runs.");

            var (ready, failed) = ModDataCache.Prepare(install, loaded);
            check(failed.Count == 0, "The packages were not built: " + string.Join(" | ", failed));
            var output = ready.Single().GeneratedData!;
            check(new[] { id, id + ".gpu_resources", id + ".stream", later, later + ".gpu_resources", later + ".stream" }.All(f => File.Exists(Path.Combine(output, f))) &&
                !Directory.GetFiles(output).Any(f => f.Contains(".patch_")), "A package is not its whole archive with both sidecars: " + string.Join(", ", Directory.GetFiles(output).Select(Path.GetFileName)));
            var built = ResourceArchive.Read(File.ReadAllBytes(Path.Combine(output, id)), File.ReadAllBytes(Path.Combine(output, id + ".gpu_resources")), File.ReadAllBytes(Path.Combine(output, id + ".stream")));
            check(built.Keys.Single() == new ResourceKey(ResourceTypes.Material, EngineHash.Murmur64A("test/mod/package_material"u8)), "The package holds other resources.");

            var staged = ModStaging.Stage(install, ready);
            check(staged.Contains(id) && staged.Contains(id + ".stream") && staged.Contains(later) && File.Exists(Path.Combine(gameData, id + ".gpu_resources")) &&
                ModStaging.Recorded(install).Contains(id), "The package is not staged under its own name: " + string.Join(", ", staged));
            check(ModStaging.Stage(install, ready).Count == staged.Count, "Staging again changed what is staged.");
            ModStaging.Unstage(install);
            check(!File.Exists(Path.Combine(gameData, id)) && !File.Exists(Path.Combine(gameData, later + ".stream")), "Unstage left the package.");
            File.WriteAllText(Path.Combine(gameData, id), "the game's own");
            try { ModStaging.Stage(install, ready); throw new Exception("Staged over a file of the game's."); }
            catch (InvalidDataException error) { check(error.Message.Contains(id) && File.ReadAllText(Path.Combine(gameData, id)) == "the game's own", "Refused for another reason: " + error.Message); }
            File.Delete(Path.Combine(gameData, id));
        });
    }

    // The synthetic game data: archive 1111111111111111 with a unit naming a material, the material naming a colour
    // lookup texture, an effect with one warm curve, a sound bank with a stream part, and a unit under the name
    // "test/mod/taken"; archive 2222222222222222 with another bank of the same name (the first archive's wins). Both
    // are in one bundle, split into 48-byte chunks (every other LZ4-coded), the archives in two index entries each.
    // A physics resource as the game lays them out: its type, then its unit's name at +0x08 (repeated at +0x38 and
    // +0x40), and a label and bodies after.
    static byte[] Physics(ulong unit)
    {
        var main = new byte[0x60];
        BinaryPrimitives.WriteUInt64LittleEndian(main, ResourceTypes.Physics);
        foreach (var at in new[] { 0x08, 0x38, 0x40 }) BinaryPrimitives.WriteUInt64LittleEndian(main.AsSpan(at), unit);
        BinaryPrimitives.WriteUInt64LittleEndian(main.AsSpan(0x50), unit); // a body's own data that happens to hold the same bits
        return main;
    }

    // A glTF 2.0 binary as Blender exports one: nodes at positions given in the unit's frame (+Y forward, +Z up), each
    // with boxes (material, low corner, high corner, in the unit's frame) as its mesh.
    internal sealed record GlbNode(string Name, int Parent, double[] At, (string Material, double[] Lo, double[] Hi)[] Boxes);

    internal static byte[] Glb(IReadOnlyList<GlbNode> nodes)
    {
        static double[] Gl(double[] p) => [p[0], p[2], -p[1]];
        var bin = new MemoryStream();
        var views = new List<object>();
        var accessors = new List<object>();
        int Add(byte[] data, int count, string type, int component)
        {
            while (bin.Length % 4 != 0) bin.WriteByte(0);
            views.Add(new { buffer = 0, byteOffset = bin.Length, byteLength = data.Length });
            bin.Write(data);
            accessors.Add(new { bufferView = views.Count - 1, componentType = component, count, type });
            return accessors.Count - 1;
        }
        static byte[] Floats(IEnumerable<double> values) => values.SelectMany(v => BitConverter.GetBytes((float)v)).ToArray();
        var materials = nodes.SelectMany(n => n.Boxes.Select(b => b.Material)).Distinct().ToList();
        var meshes = new List<object>();
        var glNodes = new List<Dictionary<string, object>>();
        for (var i = 0; i < nodes.Count; i++)
        {
            var n = nodes[i];
            var parentAt = n.Parent < 0 ? [0, 0, 0] : nodes[n.Parent].At;
            var node = new Dictionary<string, object> { ["name"] = n.Name, ["translation"] = Gl([n.At[0] - parentAt[0], n.At[1] - parentAt[1], n.At[2] - parentAt[2]]) };
            var children = Enumerable.Range(0, nodes.Count).Where(k => nodes[k].Parent == i).ToArray();
            if (children.Length > 0) node["children"] = children;
            if (n.Boxes.Length > 0)
            {
                var primitives = n.Boxes.GroupBy(b => b.Material).Select(group =>
                {
                    var (p, nm, uv, ix) = Boxes(group.ToList(), n.At);
                    return new
                    {
                        attributes = new Dictionary<string, int> { ["POSITION"] = Add(Floats(p.SelectMany(Gl)), p.Count, "VEC3", 5126), ["NORMAL"] = Add(Floats(nm.SelectMany(Gl)), nm.Count, "VEC3", 5126),
                            ["TEXCOORD_0"] = Add(Floats(uv.SelectMany(v => v)), uv.Count, "VEC2", 5126) },
                        indices = Add(ix.SelectMany(v => BitConverter.GetBytes((ushort)v)).ToArray(), ix.Count, "SCALAR", 5123),
                        material = materials.IndexOf(group.Key),
                    };
                }).ToList();
                meshes.Add(new { name = n.Name, primitives });
                node["mesh"] = meshes.Count - 1;
            }
            glNodes.Add(node);
        }
        while (bin.Length % 4 != 0) bin.WriteByte(0);
        var json = System.Text.Json.JsonSerializer.SerializeToUtf8Bytes(new
        {
            asset = new { version = "2.0" }, scene = 0, scenes = new[] { new { nodes = Enumerable.Range(0, nodes.Count).Where(k => nodes[k].Parent < 0).ToArray() } },
            nodes = glNodes, meshes, materials = materials.Select(m => new { name = m }), accessors, bufferViews = views, buffers = new[] { new { byteLength = bin.Length } },
        });
        var pad = (4 - json.Length % 4) % 4;
        var file = new MemoryStream();
        void U(uint v) => file.Write(BitConverter.GetBytes(v));
        U(0x46546C67); U(2); U((uint)(12 + 8 + json.Length + pad + 8 + bin.Length));
        U((uint)(json.Length + pad)); U(0x4E4F534A); file.Write(json); for (var k = 0; k < pad; k++) file.WriteByte(0x20);
        U((uint)bin.Length); U(0x004E4942); file.Write(bin.ToArray());
        return file.ToArray();
    }

    // Boxes as faces of 4 corners each (two triangles), relative to the node.
    static (List<double[]> P, List<double[]> N, List<double[]> Uv, List<int> I) Boxes(List<(string Material, double[] Lo, double[] Hi)> boxes, double[] at)
    {
        var (p, n, uv, ix) = (new List<double[]>(), new List<double[]>(), new List<double[]>(), new List<int>());
        foreach (var (_, lo, hi) in boxes)
            for (var axis = 0; axis < 3; axis++)
                foreach (var side in new[] { -1, 1 })
                {
                    int a = (axis + 1) % 3, b = (axis + 2) % 3;
                    var first = p.Count;
                    foreach (var (s, t) in side > 0 ? new[] { (0, 0), (1, 0), (1, 1), (0, 1) } : [(0, 0), (0, 1), (1, 1), (1, 0)])
                    {
                        var c = new double[3];
                        c[axis] = side > 0 ? hi[axis] : lo[axis];
                        c[a] = s == 0 ? lo[a] : hi[a];
                        c[b] = t == 0 ? lo[b] : hi[b];
                        p.Add([c[0] - at[0], c[1] - at[1], c[2] - at[2]]);
                        var normal = new double[3]; normal[axis] = side;
                        n.Add(normal);
                        uv.Add([s, t]);
                    }
                    ix.AddRange([first, first + 1, first + 2, first, first + 2, first + 3]);
                }
        return (p, n, uv, ix);
    }

    // A unit with two joints at +0x34 as the game lays them out: bolt (no rotation, at 0, 0.125, 0.0625) and attach_mag
    // (a quarter turn about Z, stored column-major), each joint 64 bytes, then world matrices, u16 pairs and thin names.
    internal static byte[] JointedUnit()
    {
        const int at = 0x80, n = 2;
        var unit = new byte[at + 16 + 64 * n * 2 + 4 * n + 4 * n];
        BinaryPrimitives.WriteUInt64LittleEndian(unit.AsSpan(0x40), 0x1111);
        BinaryPrimitives.WriteInt32LittleEndian(unit.AsSpan(0x34), at);
        BinaryPrimitives.WriteInt32LittleEndian(unit.AsSpan(at), n);
        void Joint(int i, float[] columnMajor, float[] position)
        {
            var j = at + 16 + 64 * i;
            foreach (var (v, k) in columnMajor.Concat(position).Concat([1f, 1f, 1f]).Select((v, k) => (v, k)))
                BinaryPrimitives.WriteSingleLittleEndian(unit.AsSpan(j + 4 * k), v);
        }
        Joint(0, [1, 0, 0, 0, 1, 0, 0, 0, 1], [0, 0.125f, 0.0625f]);
        Joint(1, [0, 1, 0, -1, 0, 0, 0, 0, 1], [0, 0, 0]); // column 0 (x axis) = (0, 1, 0): x turned onto y
        var names = at + 16 + 64 * n * 2 + 4 * n;
        BinaryPrimitives.WriteUInt32LittleEndian(unit.AsSpan(names), AnimationBones.Thin("bolt"));
        BinaryPrimitives.WriteUInt32LittleEndian(unit.AsSpan(names + 4), AnimationBones.Thin("attach_mag"));
        return unit;
    }

    static void WriteGameData(string folder)
    {
        Directory.CreateDirectory(folder);
        var unit = new byte[0x100];
        BinaryPrimitives.WriteUInt64LittleEndian(unit.AsSpan(0x40), 0x1111);
        List<float> curve = [7f, 0f, .. Enumerable.Repeat(10000f, 9), 255f, 184f, 15f, .. Enumerable.Repeat(0f, 27)];
        var bank = new ResourceKey(ResourceTypes.Hash("wwise_bank"), 0x5555);
        var first = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts>
        {
            [new(ResourceTypes.Unit, 0x3333)] = new(unit, Enumerable.Repeat((byte)7, 100).ToArray(), []),
            [new(ResourceTypes.Physics, 0x3333)] = new(Physics(0x3333), [], []),
            [new(ResourceTypes.Material, 0x1111)] = new(Material(0x2222), [], []),
            [new(ResourceTypes.Texture, 0x2222)] = new(IconImage.TextureMain(23, 8, 5, 10), Lut(), []),
            [new(ResourceTypes.Particles, 0x4444)] = new(Floats(curve), [], []),
            [bank] = new("bank-first"u8.ToArray(), [], Enumerable.Repeat((byte)9, 40).ToArray()),
            [new(ResourceTypes.Unit, EngineHash.Murmur64A("test/mod/taken"u8))] = new([1], [], []),
            [new(ResourceTypes.Unit, 0x6666)] = new(JointedUnit(), [5], []),
        });
        var second = ResourceArchive.Write(new Dictionary<ResourceKey, ResourceParts> { [bank] = new("bank-second"u8.ToArray(), [], [1, 2, 3]) });
        WriteBundles(folder, new Dictionary<string, byte[]>
        {
            ["2222222222222222"] = second.Archive, ["2222222222222222.stream"] = second.Stream,
            ["1111111111111111"] = first.Archive, ["1111111111111111.gpu_resources"] = first.Gpu, ["1111111111111111.stream"] = first.Stream,
        });
        // A loose patch file, as a session stages them: never read as game data.
        File.WriteAllText(Path.Combine(folder, "1111111111111111.patch_0"), "staged by a session");
    }

    // Archives and their companions as the game ships them: one bundle of 48-byte chunks (every other LZ4-coded), each
    // item in two index entries.
    internal static void WriteBundles(string folder, Dictionary<string, byte[]> items)
    {
        Directory.CreateDirectory(folder);
        const int chunkSize = 48;
        var chunks = new List<(ulong Offset, byte[] Stored, uint Size, byte Compression)>();
        var entries = new Dictionary<string, List<(uint ArchiveOffset, uint BundleOffset)>>();
        ulong at = 0;
        foreach (var (name, data) in items)
        {
            entries[name] = [];
            for (var start = 0; start < data.Length; start += chunkSize)
            {
                var piece = data[start..Math.Min(data.Length, start + chunkSize)];
                if (start / chunkSize < 2) entries[name].Add(((uint)start, (uint)at));
                var lz4 = chunks.Count % 2 == 1;
                chunks.Add((at, lz4 ? Lz4Literals(piece) : piece, (uint)piece.Length, (byte)(lz4 ? 3 : 0)));
                at += (ulong)piece.Length;
            }
        }
        File.WriteAllBytes(Path.Combine(folder, "bundles.00.nxa"), Dsar(chunks));
        // The DSAA index: header, 24-byte items {size, name offset, entry count, entries offset}, bundle name offsets,
        // names, then 16-byte entries {archive offset, -, bundle offset, -, bundle index at +15}.
        var names = new MemoryStream();
        var nameAt = new Dictionary<string, int>();
        var headerSize = 24 + 24 * items.Count + 4;
        foreach (var name in items.Keys.Append("bundles.00.nxa"))
        {
            nameAt[name] = headerSize + (int)names.Length;
            names.Write(Encoding.ASCII.GetBytes(name + "\0"));
        }
        var entriesAt = headerSize + (int)names.Length;
        var index = new byte[entriesAt + 16 * entries.Values.Sum(e => e.Count)];
        "DSAA"u8.CopyTo(index);
        BinaryPrimitives.WriteInt32LittleEndian(index.AsSpan(12), 1);
        BinaryPrimitives.WriteInt32LittleEndian(index.AsSpan(16), items.Count);
        var i = 0;
        var e = entriesAt;
        foreach (var (name, data) in items)
        {
            var row = index.AsSpan(24 + 24 * i++, 24);
            BinaryPrimitives.WriteUInt64LittleEndian(row, (ulong)data.Length);
            BinaryPrimitives.WriteInt32LittleEndian(row[8..], nameAt[name]);
            BinaryPrimitives.WriteInt32LittleEndian(row[12..], entries[name].Count);
            BinaryPrimitives.WriteUInt64LittleEndian(row[16..], (ulong)e);
            foreach (var (archiveOffset, bundleOffset) in entries[name])
            {
                BinaryPrimitives.WriteUInt32LittleEndian(index.AsSpan(e), archiveOffset);
                BinaryPrimitives.WriteUInt32LittleEndian(index.AsSpan(e + 8), bundleOffset);
                e += 16;
            }
        }
        BinaryPrimitives.WriteInt32LittleEndian(index.AsSpan(24 + 24 * items.Count), nameAt["bundles.00.nxa"]);
        names.ToArray().CopyTo(index, headerSize);
        File.WriteAllBytes(Path.Combine(folder, GameDataReader.IndexFile), Dsar([(0, index, (uint)index.Length, 0)]));
    }

    static byte[] Dsar(List<(ulong Offset, byte[] Stored, uint Size, byte Compression)> chunks)
    {
        var header = 32 + 32 * chunks.Count;
        var file = new byte[header + chunks.Sum(c => c.Stored.Length)];
        "DSAR"u8.CopyTo(file);
        BinaryPrimitives.WriteInt32LittleEndian(file.AsSpan(8), chunks.Count);
        var at = header;
        for (var i = 0; i < chunks.Count; i++)
        {
            var row = file.AsSpan(32 + 32 * i, 32);
            BinaryPrimitives.WriteUInt64LittleEndian(row, chunks[i].Offset);
            BinaryPrimitives.WriteUInt64LittleEndian(row[8..], (ulong)at);
            BinaryPrimitives.WriteUInt32LittleEndian(row[16..], chunks[i].Size);
            BinaryPrimitives.WriteUInt32LittleEndian(row[20..], (uint)chunks[i].Stored.Length);
            row[24] = chunks[i].Compression;
            chunks[i].Stored.CopyTo(file, at);
            at += chunks[i].Stored.Length;
        }
        return file;
    }

    // An LZ4 block of literals only (one sequence without a match).
    static byte[] Lz4Literals(byte[] data)
    {
        var block = new List<byte> { (byte)(Math.Min(data.Length, 15) << 4) };
        if (data.Length >= 15)
        {
            var rest = data.Length - 15;
            for (; rest >= 255; rest -= 255) block.Add(255);
            block.Add((byte)rest);
        }
        block.AddRange(data);
        return [.. block];
    }

    // A material naming texture `lut`, with two RGB parameters (0xB4138578 at +0 of its values, 0x5086EEA5 at +16); the
    // values start right after the records, at 0xBC.
    static byte[] Material(ulong lut)
    {
        var data = new byte[0x100];
        BinaryPrimitives.WriteUInt64LittleEndian(data.AsSpan(0x18), 0xDED20067E81BFC4F);
        BinaryPrimitives.WriteInt32LittleEndian(data.AsSpan(0x40), 1);
        BinaryPrimitives.WriteInt32LittleEndian(data.AsSpan(0x68), 2);
        BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(0x88), 0xAAAA);
        BinaryPrimitives.WriteUInt64LittleEndian(data.AsSpan(0x8C), lut);
        foreach (var (record, name, offset) in new[] { (0x94, 0xB4138578u, 0u), (0xA8, 0x5086EEA5u, 16u) })
        {
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(record), 2);
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(record + 8), name);
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(record + 12), offset);
        }
        return data;
    }

    // A material: parent at 0x18, texture slots {name, id}, parameters {type, name, offset} and their values right after
    // the records (size at 0x78), padded to 16 bytes.
    static byte[] LaidOut(ulong parent, (uint Name, ulong Id)[] textures, (uint Type, uint Name, int Offset)[] parameters, float[] values)
    {
        var at = 0x88 + 12 * textures.Length + 20 * parameters.Length;
        var data = new byte[(at + 4 * values.Length + 15) / 16 * 16];
        BinaryPrimitives.WriteUInt32LittleEndian(data, 0x120);
        BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(0x10), parent == 0 ? 0x1234u : 0);
        BinaryPrimitives.WriteUInt64LittleEndian(data.AsSpan(0x18), parent);
        BinaryPrimitives.WriteInt32LittleEndian(data.AsSpan(0x40), textures.Length);
        BinaryPrimitives.WriteInt32LittleEndian(data.AsSpan(0x68), parameters.Length);
        BinaryPrimitives.WriteInt32LittleEndian(data.AsSpan(0x78), 4 * values.Length);
        for (var i = 0; i < textures.Length; i++)
        {
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(0x88 + 4 * i), textures[i].Name);
            BinaryPrimitives.WriteUInt64LittleEndian(data.AsSpan(0x88 + 4 * textures.Length + 8 * i), textures[i].Id);
        }
        for (var i = 0; i < parameters.Length; i++)
        {
            var record = data.AsSpan(0x88 + 12 * textures.Length + 20 * i);
            BinaryPrimitives.WriteUInt32LittleEndian(record, parameters[i].Type);
            BinaryPrimitives.WriteUInt32LittleEndian(record[8..], parameters[i].Name);
            BinaryPrimitives.WriteInt32LittleEndian(record[12..], parameters[i].Offset);
        }
        for (var i = 0; i < values.Length; i++) BinaryPrimitives.WriteSingleLittleEndian(data.AsSpan(at + 4 * i), values[i]);
        return data;
    }

    static float Value(byte[] material, uint name)
    {
        int textures = BinaryPrimitives.ReadInt32LittleEndian(material.AsSpan(0x40)), parameters = BinaryPrimitives.ReadInt32LittleEndian(material.AsSpan(0x68));
        var records = 0x88 + 12 * textures;
        for (var i = 0; i < parameters; i++)
            if (BinaryPrimitives.ReadUInt32LittleEndian(material.AsSpan(records + 20 * i + 8)) == name)
                return BinaryPrimitives.ReadSingleLittleEndian(material.AsSpan(records + 20 * parameters + BinaryPrimitives.ReadInt32LittleEndian(material.AsSpan(records + 20 * i + 12))));
        throw new Exception($"no parameter {name:X8}");
    }

    // A 23 x 8 RGBA16F lookup texture with 5 mips; the top mip's values k/512 (exact halves), the rest zero.
    static byte[] Lut()
    {
        var gpu = new byte[1928];
        for (var y = 0; y < 8; y++)
            for (var x = 0; x < 23; x++)
                for (var c = 0; c < 4; c++)
                    BinaryPrimitives.WriteHalfLittleEndian(gpu.AsSpan(((y * 23 + x) * 4 + c) * 2), (Half)(((x * 8 + y) * 4 + c) / 512.0));
        return gpu;
    }

    static byte[] IconPixels()
    {
        var rgba = new byte[256 * 256 * 4];
        for (var y = 0; y < 256; y++)
            for (var x = 0; x < 256; x++)
            {
                var o = (y * 256 + x) * 4;
                rgba[o] = (byte)(x * 7 + y * 3);
                rgba[o + 1] = (byte)(x ^ y);
                rgba[o + 2] = (byte)(x * y >> 4);
                rgba[o + 3] = (x / 16 + y / 16) % 3 != 0 ? (byte)255 : (byte)(x + y);
            }
        return rgba;
    }

    // An RGBA PNG whose rows use every filter type in turn (the Python reference used filter 0 only: same pixels).
    static byte[] Png(byte[] rgba, int size = 256)
    {
        var stride = size * 4;
        var raw = new MemoryStream();
        var previous = new byte[stride];
        for (var y = 0; y < size; y++)
        {
            var line = rgba.AsSpan(y * stride, stride).ToArray();
            var filter = (byte)(y % 5);
            raw.WriteByte(filter);
            for (var i = 0; i < stride; i++)
            {
                int a = i >= 4 ? line[i - 4] : 0, b = previous[i], c = i >= 4 ? previous[i - 4] : 0, p = a + b - c;
                int pa = Math.Abs(p - a), pb = Math.Abs(p - b), pc = Math.Abs(p - c);
                raw.WriteByte((byte)(line[i] - filter switch { 0 => 0, 1 => a, 2 => b, 3 => (a + b) / 2, _ => pa <= pb && pa <= pc ? a : pb <= pc ? b : c }));
            }
            previous = line;
        }
        var compressed = new MemoryStream();
        using (var zlib = new ZLibStream(compressed, CompressionLevel.Optimal, leaveOpen: true)) zlib.Write(raw.ToArray());
        var png = new MemoryStream();
        png.Write(IconImage.PngSignature);
        void Chunk(string kind, byte[] body)
        {
            var bytes = Encoding.ASCII.GetBytes(kind).Concat(body).ToArray();
            png.Write(BigEndian((uint)body.Length));
            png.Write(bytes);
            png.Write(BigEndian(IconImage.Crc32(bytes)));
        }
        Chunk("IHDR", [.. BigEndian((uint)size), .. BigEndian((uint)size), 8, 6, 0, 0, 0]);
        Chunk("IDAT", compressed.ToArray());
        Chunk("IEND", []);
        return png.ToArray();
    }

    // A PNG of any header and image data, as given.
    static byte[] PngOf(int width, int height, byte depth, byte colour, byte[] idat)
    {
        var png = new MemoryStream();
        png.Write(IconImage.PngSignature);
        void Chunk(string kind, byte[] body)
        {
            var bytes = Encoding.ASCII.GetBytes(kind).Concat(body).ToArray();
            png.Write(BigEndian((uint)body.Length));
            png.Write(bytes);
            png.Write(BigEndian(IconImage.Crc32(bytes)));
        }
        Chunk("IHDR", [.. BigEndian((uint)width), .. BigEndian((uint)height), depth, colour, 0, 0, 0]);
        Chunk("IDAT", idat);
        Chunk("IEND", []);
        return png.ToArray();
    }

    static byte[] BigEndian(uint value)
    {
        var bytes = new byte[4];
        BinaryPrimitives.WriteUInt32BigEndian(bytes, value);
        return bytes;
    }

    static byte[] Floats(IEnumerable<float> values)
    {
        var list = values.ToList();
        var bytes = new byte[4 * list.Count];
        for (var i = 0; i < list.Count; i++) BinaryPrimitives.WriteSingleLittleEndian(bytes.AsSpan(4 * i), list[i]);
        return bytes;
    }

    static string Sha(byte[] data) => Convert.ToHexString(SHA256.HashData(data));
}
