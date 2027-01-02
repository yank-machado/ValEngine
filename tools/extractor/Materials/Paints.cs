using CUE4Parse.Compression;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Material;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.IO;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.Core.Misc;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse.UE4.Shaders;

// A drawing program of the material, as it is in the installed game. Blocks: which position each set of constants goes to.
// Resources: what goes in each texture and sampler position.
sealed record ShaderProgram(byte[] Code, List<(int Pos, Paints.Block Type)> Blocks,
    List<(bool Sample, int Pos, Paints.Block From, int Index)> Resources);

// Complete paint: both programs, the numbers already computed for this skin and the textures in the order the program asks for
// them.
sealed record Paint(int Blend, int Priority, bool Object, bool TwoSided, float Cut, ShaderProgram Vertex, ShaderProgram Pixel, float[] Stats,
    List<float[]> Globals, List<(int Texture, int Type, int Address)> Textures) {
    public Func<Dictionary<string, float>, Dictionary<string, FLinearColor>, float[]>? Rebuild;
    public Func<string, float?>? Number;
    public Func<string, FLinearColor?>? Color;  // the same numbers with some parameters replaced
}

// Reads from the installed game how each weapon material is drawn. None of this goes to the project: it stays only in the local
// data folder, with the textures.
sealed class Paints {
    // Global and the following ones: one per collection of global values
    public enum Block { Loose, Camera, Piece, Sun, IndirectLight, Material, Vertices, Other, Sheet, Mesh, Global, Ribbon = 20, Baked, BakedImages }

    // A person's materials bring the bluish outline of allies turned on. The game does not show it on one's own arms, and the bots are
    // enemies, with the outline the application draws.
    public bool OfPerson { get; init; }

    readonly DefaultFileProvider game;
    readonly Materials mats;
    Dictionary<string, (FIoStoreShaderCodeArchive A, int I)>? map;
    IoStoreReader[] readers = [];
    public readonly SortedDictionary<string, int> Notices = [];
    void Notify(string m) => Notices[m] = Notices.GetValueOrDefault(m) + 1;

    public Paints(DefaultFileProvider game, Materials mats) {
        this.game = game;
        this.mats = mats;
        game.ReadShaderMaps = true;
    }

    // Program types, in order of preference: main pass without dynamic shadow, for skinned mesh.
    // skinned weapon, flat particle and particle with model
    public const ulong WithBones = 0x391C2B78C893A52A, OfSheet = 0x1ADEFAD780CD16C5, FromMesh = 0x6D728306D56D412F,
        ScreenSpace = 0x9F41D10D68BB52D8, OfRibbon = 0x2F7FB09897DDA57C;
    // the last ones are the clip plane variant, the only one some materials bring
    // of the scenery, with baked light and without it
    static readonly ulong[] ScenerySides = [0x223EEC4DBC63188C, 0x8DB39886A49F18DC, 0xB7AF948C9CF45243, 0xBB8AB5A8A72BE85C, 0xD70344EFA97B7BE3,
        0xF314B6F1A1E3802A, 0x4340E95EF48E9118, 0xCA75E91EBE319AB0, 0xDFEC663F92F36841];
    internal static readonly ulong[] PixelStage = [0x8F1AA70564BEA165, 0x5C618675E3F8D84C, 0xE354371DAC093CAC],
        VertexStage = [0x4340E95EF48E9118, 0xCA75E91EBE319AB0, 0xDFEC663F92F36841];
    static Block Type(FHashedName h) => (h.Hash >> 48) switch { 0xF10C => Block.Camera, 0x6092 => Block.Piece,
        0x9721 => Block.Sun, 0xCAFB => Block.IndirectLight, 0x426D => Block.Vertices, 0x8EB4 => Block.Sheet, 0x4BA6 => Block.Mesh,
        0x83C9 => Block.Ribbon, 0x365A => Block.Baked, 0x198D => Block.BakedImages, _ => Block.Other };

    void Open() {
        if (map != null) return;
        map = [];
        readers = [.. game.MountedVfs.OfType<IoStoreReader>()];
        foreach (var a in game.Files.Values.Where(f => f.Extension == "ushaderbytecode" && f.Path.Contains("SM5")
            && !f.Path.Contains("Global")).AsParallel().Select(f => {
            using var r = f.CreateReader();
            return new FShaderCodeArchive(r).SerializedShaders as FIoStoreShaderCodeArchive;
        }).OfType<FIoStoreShaderCodeArchive>())
            for (var i = 0; i < a.ShaderMapHashes.Length; i++) map.TryAdd(a.ShaderMapHashes[i].ToString()!, (a, i));
    }

    byte[]? Code(string set, int index) {
        Open();
        if (!map!.TryGetValue(set, out var q)) return null;
        var s = q.A.ShaderEntries[q.A.ShaderIndices[q.A.ShaderMapEntries[q.I].ShaderIndicesOffset + index]];
        var g = q.A.ShaderGroupEntries[s.ShaderGroupIndex];
        var id = q.A.ShaderGroupIoHashes[s.ShaderGroupIndex];
        if (readers.FirstOrDefault(r => r.DoesChunkExist(id)) is not {} l) return null;
        var c = l.Read(id);
        var b = g.CompressedSize == g.UncompressedSize ? c : Compression.Decompress(c, (int)g.UncompressedSize,
            CompressionMethod.Oodle);
        return b[(int)s.UncompressedOffsetInGroup..];
    }

    // The color that the Low version of a material always multiplies its texture by, when it is written in the program and not in a parameter.
    public FLinearColor? WrittenTint(UMaterial m) {
        if (ForLow(m) is not {} sm) return null;
        foreach (var s in ((FMaterialShaderMapContent)sm.Content).OrderedMeshShaderMaps.SelectMany(q => q.Shaders)) {
            if (Code(sm.ResourceHash!.ToString()!, s.ResourceIndex) is not {} b) continue;
            var ini = b.AsSpan().IndexOf("DXBC"u8);
            if (ini < 0) continue;
            int I(int o) => BitConverter.ToInt32(b, o);
            for (var k = 0; k < I(ini + 28); k++) {
                var p = ini + I(ini + 32 + k * 4);
                if (I(p) is not (0x58454853 or 0x52444853) || I(p + 8) >> 16 != 0) continue;  // only what paints: a vertex program scales other things
                var sampled = new HashSet<int>();  // registers that come straight from a texture
                for (var (o, end) = (p + 16, p + 8 + I(p + 4)); o < end;) {
                    const int temporary = 0, written = 4, sample = 69, multiply = 56, block = 53;
                    var op = I(o) & 0x7ff;
                    var n = op == block ? I(o + 4) : I(o) >> 24 & 0x7f;
                    if (n <= 0) break;
                    var q = o + 4;
                    for (var more = op != block && I(o) < 0; more; q += 4) more = I(q) < 0;
                    int Kind(int at) => I(at) >> 12 & 0xff;
                    if (op is >= sample and <= sample + 5 && Kind(q) == temporary) sampled.Add(I(q + 4));
                    else if (op == multiply && Kind(q) == temporary && I(q + 8) >= 0 && Kind(q + 8) == temporary && sampled.Contains(I(q + 12))
                        && Kind(q + 16) == written && (I(q + 16) & 3) == 2) {
                        float F(int i) => BitConverter.ToSingle(b, q + 20 + i * 4);
                        if (F(0) is > 0 and <= 1 && F(1) is > 0 and <= 1 && F(2) is > 0 and <= 1 && F(3) == 0)  // over 1 it is a glow
                            return new FLinearColor(F(0), F(1), F(2), 1);
                    }
                    o += n * 4;
                }
            }
        }
        return null;
    }

    // How many rows of each constant block the program declares.
    static Dictionary<int, int> Lines(byte[] b, int ini) {
        var r = new Dictionary<int, int>();
        int I(int o) => BitConverter.ToInt32(b, o);
        var n = I(ini + 28);
        for (var k = 0; k < n; k++) {
            var p = ini + I(ini + 32 + k * 4);
            if (I(p) is not (0x58454853 or 0x52444853)) continue;
            var end = p + 8 + I(p + 4);
            for (var o = p + 16; o < end;) {
                var t = I(o);
                var op = t & 0x7ff;
                var tam = op == 53 ? I(o + 4) : t >> 24 & 0x7f;
                if (tam <= 0) break;
                if (op == 89 && tam == 4) r[I(o + 8)] = I(o + 12);
                o += tam * 4;
            }
        }
        return r;
    }

    // The game's collections of global values, by the identity the material keeps. The default value applies: whoever changes it
    // during the match is the game's logic.
    public sealed record Collections(string Name, List<string> E, List<string> V) {
        int Ini => (E.Count + 3) / 4 * 4;
        static int Finds(List<string> l, string n) => l.FindIndex(x => x.Equals(n, StringComparison.OrdinalIgnoreCase));
        public float[] Rebuild(float[] l, Dictionary<string, float> e, Dictionary<string, FLinearColor> c) {
            l = [.. l];
            foreach (var (k, x) in e)
                if (Finds(E, k) is >= 0 and var i) l[i] = x;
            foreach (var (k, x) in c)
                if (Finds(V, k) is >= 0 and var i) {
                    i = Ini + i * 4;
                    l[i] = x.R;
                    l[i + 1] = x.G;
                    l[i + 2] = x.B;
                    l[i + 3] = x.A;
                }
            return l;
        }
        public float? Number(float[] l, string n) => Finds(E, n) is >= 0 and var i ? l[i] : null;
        public FLinearColor? Color(float[] l, string n) => Finds(V, n) is >= 0 and var i ? new FLinearColor(l[i = Ini + i * 4],
            l[i + 1], l[i + 2], l[i + 3]) : null;
    }

    public readonly Dictionary<float[], Collections> Owners = [];  // which collection each set of global values came from
    Dictionary<string, float[]>? collections;
    CUE4Parse.UE4.Assets.IPackage? ofMaterial;

    float[] Collection(FGuid id) {
        if (collections == null) {
            collections = [];
            foreach (var k in game.Files.Keys.Where(k => k.EndsWith(".uasset") && k[(k.LastIndexOf('/') + 1)..] is var n
                && (n.Contains("MPC") || n.Contains("_MC") || n.Contains("Gachapon_VFX")
                || n.Contains("Collection", StringComparison.OrdinalIgnoreCase)
                || n.Contains("GlobalParam", StringComparison.OrdinalIgnoreCase))))
                if (game.TryLoadPackage(k, out var pac)) Store(pac);
        }
        // Name outside the pattern: searches the packages the material itself uses (its functions, up to four steps). Without
        // this the gold of the Evori creature came out almost black.
        if (!collections.ContainsKey(id.ToString()) && ofMaterial != null) {
            var queue = new Queue<(CUE4Parse.UE4.Assets.IPackage P, int N)>();
            queue.Enqueue((ofMaterial, 0));
            var already = new HashSet<string>();
            while (queue.Count > 0 && already.Count < 400 && !collections.ContainsKey(id.ToString())) {
                var (pk, n) = queue.Dequeue();
                if (pk is not CUE4Parse.UE4.Assets.IoPackage io) continue;
                foreach (var q in io.ImportedPackages.Value)
                    if (q != null && already.Add(q.Name)) {
                        Store(q);
                        if (n < 4) queue.Enqueue((q, n + 1));
                    }
            }
        }
        void Store(CUE4Parse.UE4.Assets.IPackage pac) {
            foreach (var o in pac.GetExports().OfType<UMaterialParameterCollection>()) {
                var e = o.GetOrDefault<FStructFallback[]>("ScalarParameters", []);
                var v = o.GetOrDefault<FStructFallback[]>("VectorParameters", []);
                var l = new float[((e.Length + 3) / 4 + v.Length) * 4];
                var ini = (e.Length + 3) / 4 * 4;
                for (var i = 0; i < e.Length; i++) l[i] = e[i].GetOrDefault<float>("DefaultValue");
                for (var i = 0; i < v.Length; i++) {
                    var c = v[i].GetOrDefault<FLinearColor>("DefaultValue");
                    l[ini + i * 4] = c.R;
                    l[ini + i * 4 + 1] = c.G;
                    l[ini + i * 4 + 2] = c.B;
                    l[ini + i * 4 + 3] = c.A;
                }
                collections[o.GetOrDefault<FGuid>("StateId").ToString()] = l;
                Owners[l] = new(o.Name, [.. e.Select(x => x.GetOrDefault<FName>("ParameterName").Text)],
                    [.. v.Select(x => x.GetOrDefault<FName>("ParameterName").Text)]);
            }
        }
        if (collections.TryGetValue(id.ToString(), out var r)) return r;
        Notify("global values not found, read as zero: " + whose + " " + id);
        return new float[64];
    }

    string whose = "";

    ShaderProgram? Assemble(string set, FShader s, List<float[]>? globals = null) {
        if (Code(set, s.ResourceIndex) is not {} b) return null;
        var ini = b.AsSpan().IndexOf("DXBC"u8);
        if (ini < 0) return null;
        var blocks = new Dictionary<int, Block>();
        foreach (var p in s.ParameterMapInfo.LooseParameterBuffers) blocks[p.BaseIndex] = Block.Loose;
        foreach (var u in s.ParameterMapInfo.UniformBuffers) blocks[u.BaseIndex] = Block.Material;
        for (var i = 0; i < s.UniformBufferParameters.Length; i++)
            blocks[s.UniformBufferParameters[i].BaseIndex] = Type(s.UniformBufferParameterStructs[i]);
        // Table before the code: mask and five lists (buffers, samplers, writes, signatures and textures) with (block, item,
        // position).
        var rec = new List<(bool, int, Block, int)>();
        var o = 4;
        var l = new uint[5][];
        for (var k = 0; k < 5; k++) {
            var n = BitConverter.ToInt32(b, o);
            o += 4;
            if (n < 0 || o + n * 4 > ini) return null;
            l[k] = [.. Enumerable.Range(0, n).Select(i => BitConverter.ToUInt32(b, o + i * 4))];
            o += n * 4;
        }
        var mask = BitConverter.ToUInt32(b, 0);
        var ownerOf = new HashSet<(int, int)>();
        foreach (var k in new[] { 0, 1, 4 })
            for (var u = 0; u < 32; u++)
                if ((mask >> u & 1) != 0 && u < l[k].Length && l[k][u] != 0)
                    for (var i = (int)l[k][u]; i < l[k].Length && l[k][i] != 0xffffffff && l[k][i] >> 24 == u; i++) {
                        rec.Add((k == 1, (int)(l[k][i] & 0xff), blocks.GetValueOrDefault(u, Block.Other),
                            (int)(l[k][i] >> 8 & 0xffff)));
                        ownerOf.Add(((int)(l[k][i] & 0xff), u));
                    }
        if (globals is { Count: > 0 }) {
            // What is left is the material's block and the collections'. The material's is the one that brings the textures;
            // without textures, the one that fits no collection or the last.
            var free = blocks.Where(q => q.Value == Block.Material).Select(q => q.Key).Order().ToList();
            var lin = Lines(b, ini);
            int Uses(int u) => lin.GetValueOrDefault(u);
            var largest = globals.Max(g => g.Length / 4);
            int? owner = free.Where(u => rec.Any(r => r.Item3 == Block.Material && ownerOf.Contains((r.Item2, u)))).Cast<int?>()
                .FirstOrDefault() ?? free.Where(u => Uses(u) > largest).Cast<int?>().FirstOrDefault();
            if (owner == null && free.Count > globals.Count) owner = free[^1];
            if (owner == null && free.Count > 0)
                Notify(
                    $"could not separate global and material values: {string.Join(" ", free.Select(u => u + "=" + Uses(u)))} collections {string.Join(" ", globals.Select(g => g.Length / 4))}");
            var k2 = 0;
            foreach (var u in free)
                if (u != owner && k2 < globals.Count) blocks[u] = Block.Global + k2++;
        }
        foreach (var t in s.ParameterMapInfo.SRVs) rec.Add((false, t.BaseIndex, Block.Loose, 0));
        foreach (var t in s.ParameterMapInfo.TextureSamplers) rec.Add((true, t.BaseIndex, Block.Loose, 0));
        return new ShaderProgram(b[ini..(ini + BitConverter.ToInt32(b, ini + 24))], [.. blocks.Select(q => (q.Key, q.Value))],
            rec);
    }

    // The Direct3D 11 version the game draws with "Material Quality" on Low. A material that is the same on every quality has a
    // single version, recorded as Num.
    public static FMaterialShaderMap? ForLow(UMaterialInterface m) => (m.LoadedMaterialResources ?? [])
        .Select(r => r.LoadedShaderMap).Where(r => r?.ShaderMapId.FeatureLevel == ERHIFeatureLevel.SM5)
        .OrderBy(r => r!.ShaderMapId.QualityLevel switch { EMaterialQualityLevel.Low => 0, EMaterialQualityLevel.Num => 1,
            EMaterialQualityLevel.Medium => 2, _ => 3 }).FirstOrDefault();

    static bool? IsObject(IPropertyHolder o) => o.TryGetValue(out FName mode, "TranslucencyDepthMode")
        ? mode.Text.EndsWith("ObjectTranslucency") : null;

    // The material's preliminary math: a stack of values of up to four numbers.
    static float[] Compute(byte[] d, int p, int end, Func<int, (float[] V, int N)> parameter, Func<int, int,
        (float L, float A)>? size = null) {
        var stack = new Stack<(float[] V, int N)>();
        void Um(Func<float, float> f) {
            var a = stack.Pop();
            stack.Push((Array.ConvertAll(a.V, x => f(x)), a.N));
        }
        void Two(Func<float, float, float> f) {
            var b = stack.Pop();
            var a = stack.Pop();
            float V((float[] V, int N) q, int i) => q.N == 1 ? q.V[0] : q.V[i];
            stack.Push(([.. Enumerable.Range(0, 4).Select(i => f(V(a, i), V(b, i)))], Math.Max(a.N, b.N)));
        }
        while (p < end) {
            var op = d[p++];
            switch (op) {
                case 0:
                    break;
                case 1:
                    p++;
                    stack.Push((new float[4], 4));
                    break;
                case 2:
                    {
                        var n = d[p++];
                        if (n is < 1 or > 4) throw new NotSupportedException("constant of type " + n);
                        var v = new float[4];
                        for (var i = 0; i < n; i++) v[i] = BitConverter.ToSingle(d, p + i * 4);
                        p += n * 4;
                        stack.Push((v, n));
                        break;
                    }
                case 3:
                    stack.Push(parameter(BitConverter.ToUInt16(d, p)));
                    p += 2;
                    break;
                case 4:
                    Two((a, b) => a + b);
                    break;
                case 5:
                    Two((a, b) => a - b);
                    break;
                case 6:
                    Two((a, b) => a * b);
                    break;
                case 7:
                    Two((a, b) => b != 0 ? a / b : a == 0 ? 0 : MathF.CopySign(1e30f, a));
                    /* dividing by zero gives a huge number (infinity would become NaN when going from one frame to the next): area 0 of an effect means no effect, and with 0 here the Kuronami water came out black */
                    break;
                case 8:
                    Two((a, b) => b == 0 ? 0 : a % b);
                    break;
                case 9:
                    Two(MathF.Min);
                    break;
                case 10:
                    Two(MathF.Max);
                    break;
                case 11:
                    {
                        var c = stack.Pop();
                        var b = stack.Pop();
                        var a = stack.Pop();
                        float V((float[] V, int N) q, int i) => q.N == 1 ? q.V[0] : q.V[i];
                        stack.Push(([.. Enumerable.Range(0, 4).Select(i => MathF.Min(MathF.Max(V(a, i), V(b, i)), V(c, i)))],
                            a.N));
                        break;
                    }
                case 12:
                    Um(MathF.Sin);
                    break;
                case 13:
                    Um(MathF.Cos);
                    break;
                case 14:
                    Um(MathF.Tan);
                    break;
                case 15:
                    Um(MathF.Asin);
                    break;
                case 16:
                    Um(MathF.Acos);
                    break;
                case 17:
                    Um(MathF.Atan);
                    break;
                case 18:
                    Two(MathF.Atan2);
                    break;
                case 19:
                    {
                        var b = stack.Pop();
                        var a = stack.Pop();
                        var s = 0f;
                        for (var i = 0; i < Math.Max(a.N, b.N); i++)
                            s += (a.N == 1 ? a.V[0] : a.V[i]) * (b.N == 1 ? b.V[0] : b.V[i]);
                        stack.Push(([s, s, s, s], 1));
                        break;
                    }
                case 20:
                    // cross product: the flame that climbs the weapon in the RES K.O variant
                    {
                        var b = stack.Pop().Item1;
                        var a = stack.Pop().Item1;
                        stack.Push(([a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0], 0], 3));
                        break;
                    }
                case 21:
                    Um(MathF.Sqrt);
                    break;
                case 22:
                    Um(x => x == 0 ? 0 : 1 / x);
                    break;
                case 23:
                    {
                        var a = stack.Pop();
                        var s = MathF.Sqrt(a.V.Take(a.N).Sum(x => x * x));
                        stack.Push(([s, s, s, s], 1));
                        break;
                    }
                case 24:
                    {
                        var a = stack.Pop();
                        var s = MathF.Sqrt(a.V.Take(a.N).Sum(x => x * x));
                        stack.Push((Array.ConvertAll(a.V, x => s > 0 ? x / s : 0), a.N));
                        break;
                    }
                case 25:
                    Um(x => Math.Clamp(x, 0, 1));
                    break;
                case 26:
                    Um(MathF.Abs);
                    break;
                case 27:
                    Um(MathF.Floor);
                    break;
                case 28:
                    Um(MathF.Ceiling);
                    break;
                case 29:
                    Um(x => MathF.Floor(x + .5f));
                    break;
                case 30:
                    Um(MathF.Truncate);
                    break;
                case 31:
                    Um(x => MathF.Sign(x));
                    break;
                case 32:
                    Um(x => x - MathF.Floor(x));
                    break;
                case 33:
                    Um(x => x - MathF.Truncate(x));
                    break;
                case 34:
                    Um(MathF.Log2);
                    break;
                case 35:
                    Um(MathF.Log10);
                    break;
                case 36:
                    {
                        var n = d[p];
                        var a = stack.Pop();
                        var v = new float[4];
                        for (var i = 0; i < n; i++) {
                            var c = d[p + 1 + i];
                            v[i] = c < 4 ? a.N == 1 ? a.V[0] : a.V[c] : 0;
                        }
                        p += 5;
                        stack.Push((v, n));
                        break;
                    }
                case 37:
                    {
                        var b = stack.Pop();
                        var a = stack.Pop();
                        var v = new float[4];
                        for (var i = 0; i < 4; i++) v[i] = i < a.N ? a.V[i] : i - a.N < b.N ? b.V[i - a.N] : 0;
                        stack.Push((v, Math.Min(4, a.N + b.N)));
                        break;
                    }
                // Size of the texture (38) or of one of its points (39): number of the name, index and owner of the parameter,
                // and its place in the material's list.
                case 38:
                case 39:
                    {
                        if (size == null) throw new NotSupportedException("tally " + op);
                        var (l, a) = size(BitConverter.ToUInt16(d, p), BitConverter.ToInt32(d, p + 7));
                        p += 11;
                        stack.Push((op == 38 ? [l, a, 0, 0] : [l > 0 ? 1 / l : 0, a > 0 ? 1 / a : 0, 0, 0], 2));
                        break;
                    }
                default:
                    throw new NotSupportedException("tally " + op);
            }
        }
        var r = stack.Pop();
        return r.N == 1 ? [r.V[0], r.V[0], r.V[0], r.V[0]] : r.V;
    }

    // A material made of layers has the same parameter in each one of them, and each one with a value of its own.
    static string InLayer(string name, EMaterialParameterAssociation of, int index) =>
        of == EMaterialParameterAssociation.GlobalParameter || index < 0 ? name : $"{name}|{of}|{index}";
    static string InLayer(string name, FMaterialParameterInfo? q) => q == null ? name : InLayer(name, q.Association, q.Index);

    public Paint? Read(string name, ulong type = WithBones, Swap? swap = null, bool rigid = false, ulong[]? pixelOnly = null) {
        if (name == "" || !game.TryLoadPackageObject(name, out var ob) || ob is not UMaterialInterface u) return null;
        var esc = new Dictionary<string, float>(StringComparer.OrdinalIgnoreCase);
        var vet = new Dictionary<string, FLinearColor>(StringComparer.OrdinalIgnoreCase);
        var tx = new Dictionary<string, UTexture?>(StringComparer.OrdinalIgnoreCase);
        if (OfPerson) esc["Fresnel Intensity"] = 0;
        if (swap != null) {
            foreach (var (k, v) in swap.Stats) esc[k] = v;
            foreach (var (k, v) in swap.Colors) vet[k] = v;
            foreach (var (k, v) in swap.Textures)
                if (game.TryLoadPackage(v, out var pt) && pt.GetExports().OfType<UTexture>().FirstOrDefault() is {} fresh)
                    tx[k] = fresh;
        }
        EBlendMode? blend = null;
        bool? two = null;
        float? cut = null;
        int? priority = null;
        bool? isObject = null;
        UMaterialInterface? owner = null;
        FPackageIndex[]? refs = null;
        UMaterial? root = null;
        for (UMaterialInterface? x = u; x != null; x = (x as UMaterialInstance)?.Parent?.Load<UMaterialInterface>()) {
            if (owner == null && x.LoadedMaterialResources?.Any(r => r.LoadedShaderMap != null) == true) owner = x;
            if (refs == null && owner != null && x.TryGetValue(out FStructFallback ce, "CachedExpressionData")
                && ce.TryGetValue(out FPackageIndex[] rt, "ReferencedTextures") && rt.Length > 0)
                refs = rt;
            if (x is UMaterial m) {
                root = m;
                blend ??= m.BlendMode;
                two ??= m.TwoSided;
                cut ??= m.OpacityMaskClipValue;
                priority ??= m.GetOrDefault("SortPriorityOffset", 0);
                isObject ??= IsObject(m) == true;
            }
            if (x is not UMaterialInstanceConstant mi) continue;
            foreach (var s in mi.ScalarParameterValues) esc.TryAdd(InLayer(s.Name, s.ParameterInfo), s.ParameterValue);
            foreach (var v in mi.VectorParameterValues)
                if (v.ParameterValue is {} c) vet.TryAdd(InLayer(v.Name, v.ParameterInfo), c);
            foreach (var t in mi.TextureParameterValues)
                if (t.ParameterValue?.Load() is UTexture tt) tx.TryAdd(InLayer(t.Name, t.ParameterInfo), tt);
            if (mi.BasePropertyOverrides is {} b) {
                if (b.bOverride_BlendMode) blend ??= b.BlendMode;
                if (b.bOverride_TwoSided) two ??= b.TwoSided;
                if (b.bOverride_OpacityMaskClipValue) cut ??= b.OpacityMaskClipValue;
                // Without the override flag, Unreal stores here the value it resolved from the parent, so a stored value always counts.
                if (mi.TryGetValue(out FStructFallback own, "BasePropertyOverrides")) {
                    if (own.TryGetValue(out int stored, "SortPriorityOffset")) priority ??= stored;
                    else if (own.GetOrDefault<bool>("bOverride_SortPriorityOffset")) priority ??= 0;
                    isObject ??= IsObject(own);
                    if (own.GetOrDefault<bool>("bOverride_TranslucencyDepthMode")) isObject ??= false;
                }
            }
        }
        if (blend == EBlendMode.BLEND_AlphaHoldout) return null;
        if (owner == null || root == null) {
            Notify("material without its own program");
            return null;
        }
        var sm = ForLow(owner);
        if (sm == null) {
            Notify("material without a Direct3D 11 version");
            return null;
        }
        var ct = (FMaterialShaderMapContent)sm.Content;
        var mesh = ct.OrderedMeshShaderMaps.FirstOrDefault(m => m.VertexFactoryTypeName.Hash == type)
            ?? (rigid ? ct.OrderedMeshShaderMaps.FirstOrDefault(m => m.VertexFactoryTypeName.Hash == ScreenSpace) : null);
        if (mesh == null && pixelOnly != null)  // the pixel program is the same for the other ways of placing a model
            mesh = ct.OrderedMeshShaderMaps.FirstOrDefault(m => m.Shaders.Any(s => s != null) && m.ShaderTypes.Any(h => pixelOnly.Contains(h.Hash)));
        if (mesh == null) {
            Notify(type == WithBones ? "material without a skinned mesh version" : type == ScreenSpace
                ? "reticle without a screen version" : "material without a particle version");
            return null;
        }
        FShader? Find(ulong[] types) => types.Select(t => mesh.Shaders.Where((_, i) => mesh.ShaderTypes[i].Hash == t)
            .FirstOrDefault()).FirstOrDefault(s => s != null);
        whose = u.Name;
        ofMaterial = root.Owner;
        var globals = ct.MaterialCompilationOutput.UniformExpressionSet.ParameterCollections.Select(Collection).ToList();
        if (Find(pixelOnly == null ? VertexStage : ScenerySides) is not {} sv || Find(pixelOnly ?? PixelStage) is not {} sp
            || Assemble(sm.ResourceHash!.ToString()!, sv, globals) is not {} vs
            || Assemble(sm.ResourceHash!.ToString()!, sp, globals) is not {} ps) {
            Notify(
                $"main pass programs not found: {u.Name} ({(Find(VertexStage) == null ? "without vertex" : Find(PixelStage) == null ? "without pixel" : "code unreadable")})");
            return null;
        }

        if (Environment.GetEnvironmentVariable("EXTRACTOR_DUMP") is {} dp
            && (mesh.VertexFactoryTypeName.Hash == ScreenSpace
            || u.Name.Contains(Environment.GetEnvironmentVariable("EXTRACTOR_DUMP_NAME") ?? "?",
            StringComparison.OrdinalIgnoreCase))) {
            File.WriteAllBytes($"{dp}/{u.Name}.vs", vs.Code);
            File.WriteAllBytes($"{dp}/{u.Name}.ps", ps.Code);
            Console.WriteLine(
                $"   despejo {u.Name} vs {string.Join(" ", vs.Blocks)} | {string.Join(" ", vs.Resources)} | ps {string.Join(" ", ps.Blocks)} | {string.Join(" ", ps.Resources)}");
        }
        var e = ct.MaterialCompilationOutput.UniformExpressionSet;
        string KeyOf(FMemoryImageMaterialParameterInfo q) => InLayer(q.Name.Text, q.Association, q.Index);
        UTexture? Texture(string? n, int i) => (n == null ? null : tx.GetValueOrDefault(e.UniformTextureParameters.SelectMany(q => q)
                .FirstOrDefault(q => q.TextureIndex == i && q.ParameterInfo.Name.Text == n) is {} own ? KeyOf(own.ParameterInfo) : n))
            ?? (refs != null && i < refs.Length ? refs[i].Load() as UTexture
            : root.ReferencedTextures.ElementAtOrDefault(i)?.Load() as UTexture);
        (float, float) Size(int n, int i) => Texture(e.UniformPreshaderData.Names?.ElementAtOrDefault(n).Text, i) is {} t
            ? (t.PlatformData.SizeX, t.PlatformData.SizeY) : (0, 0);
        float[] Counts(Dictionary<string, float> mE, Dictionary<string, FLinearColor> mV) {
            var num = new float[Math.Max(4, (int)e.UniformPreshaderBufferSize * 4)];
            (float[], int) Parameter(int i) {
                var q = e.UniformNumericParameters[i];
                var (n, key) = (q.ParameterInfo.Name.Text, KeyOf(q.ParameterInfo));
                if (q.ParameterType == EMaterialParameterType.Scalar) {
                    var v = mE.TryGetValue(n, out var f) || esc.TryGetValue(key, out f) ? f : Convert.ToSingle(q.Value);
                    return ([v, v, v, v], 1);
                }
                if (q.ParameterType == EMaterialParameterType.Vector) {
                    var c = mV.TryGetValue(n, out var f) || vet.TryGetValue(key, out f) ? f : (FLinearColor)q.Value!;
                    return ([c.R, c.G, c.B, c.A], 4);
                }
                if (q.Value is FVector4 z) return ([(float)z.X, (float)z.Y, (float)z.Z, (float)z.W], 4);
                Notify("parameter of type " + q.ParameterType);
                return (new float[4], 1);
            }
            foreach (var h in e.UniformPreshaders.OfType<FMaterialUniformPreshaderHeader_5_1>()) {
                var v = Compute(e.UniformPreshaderData.Data, (int)h.OpcodeOffset, (int)(h.OpcodeOffset + h.OpcodeSize), Parameter,
                    Size);
                for (var k = 0; k < h.NumFields; k++) {
                    var f = e.UniformPreshaderFields![h.FieldIndex + k];
                    var n = f.Type switch { EShaderValueType.Float1 => 1, EShaderValueType.Float2 => 2,
                        EShaderValueType.Float3 => 3, EShaderValueType.Float4 => 4, _ => 0 };
                    if (n == 0) Notify("field of type " + f.Type);
                    for (var i = 0; i < n; i++) num[f.BufferOffset + i] = v[(int)f.ComponentIndex + i];
                }
            }
            return num;
        }
        var num = Counts([], []);
        var ts = new List<(int, int, int)>();
        for (var k = 0; k < e.UniformTextureParameters.Length; k++)
            foreach (var q in e.UniformTextureParameters[k]) {
                var t = tx.GetValueOrDefault(KeyOf(q.ParameterInfo))
                    ?? (refs != null && q.TextureIndex < refs.Length ? refs[q.TextureIndex].Load() as UTexture
                    : root.ReferencedTextures.ElementAtOrDefault(q.TextureIndex)?.Load() as UTexture);
                var id = k == 0 && t is UTexture2D || k == 1 && t is UTextureCube ? mats.AnyTex(t) : -1;
                if (id < 0)
                    Notify(
                        $"texture not read (type {k}): {t?.GetType().Name} {t?.Name} {t?.Format} {t?.PlatformData.SizeX}x{t?.PlatformData.SizeY} em {root.Name}");
                bool Is(string s, string address) => t?.GetOrDefault<FName>(s).Text.EndsWith(address) == true;
                // Point: without blending neighboring points. The variants' color tables have one row per color, and blending two
                // turned the Blackspyre gold into pink
                // Mirrored: the Heart Splitter gradient goes back and forth; repeated, its two end colors met in a hard line
                ts.Add((id, k, (Is("AddressX", "TA_Clamp") ? 1 : 0) | (Is("AddressY", "TA_Clamp") ? 2 : 0)
                    | (Is("Filter", "TF_Nearest") || Is("LODGroup", "TEXTUREGROUP_Pixels2D") ? 4 : 0)
                    | (Is("AddressX", "TA_Mirror") ? 8 : 0) | (Is("AddressY", "TA_Mirror") ? 16 : 0)));
            }
        if (Environment.GetEnvironmentVariable("EXTRACTOR_DUMP_NAME") is {} dn
            && u.Name.Contains(dn, StringComparison.OrdinalIgnoreCase))
            Console.WriteLine(
                $"   names {u.Name}: {string.Join(";", e.UniformNumericParameters.Select(q => q.ParameterInfo.Name.Text + ":" + q.ParameterType + "=" + q.Value))}\n   numbers {u.Name}: {string.Join(" ", num.Chunk(4).Select((c, i) => $"[{i}]({string.Join(",", c.Select(x => x.ToString("0.###", System.Globalization.CultureInfo.InvariantCulture)))})"))} textures {string.Join(" ", ts.Select(t => t.Item1))} swaps {string.Join(" ", vet.Select(x => x.Key + "=" + x.Value))}");
        var mode = blend switch { EBlendMode.BLEND_Masked => 1, EBlendMode.BLEND_Translucent => 2, EBlendMode.BLEND_Additive => 3,
            EBlendMode.BLEND_Modulate => 4, EBlendMode.BLEND_AlphaComposite => 5, _ => 0 };
        return new Paint(mode, priority ?? 0, isObject == true, two == true, cut ?? .3333f, vs, ps, num, globals, ts) { Rebuild = Counts,
            Number = n => esc.TryGetValue(n, out var f) ? f
            : e.UniformNumericParameters.Where(q => q.ParameterType == EMaterialParameterType.Scalar
            && q.ParameterInfo.Name.Text.Equals(n, StringComparison.OrdinalIgnoreCase))
            .Select(q => (float?)Convert.ToSingle(q.Value)).FirstOrDefault(), Color = n => vet.TryGetValue(n, out var f) ? f
            : e.UniformNumericParameters.Where(q => q.ParameterType == EMaterialParameterType.Vector
            && q.ParameterInfo.Name.Text.Equals(n, StringComparison.OrdinalIgnoreCase)).Select(q => (FLinearColor?)q.Value)
            .FirstOrDefault() };
    }

    // One entry per material, in the same order: 0 (no paint) or 1 and the paint.
    public static void Write(BinaryWriter w, List<Paint?> l) {
        void ShaderProgram(ShaderProgram p) {
            w.Write(p.Code.Length);
            w.Write(p.Code);
            w.Write(p.Blocks.Count);
            foreach (var (a, b) in p.Blocks) {
                w.Write(a);
                w.Write((int)b);
            }
            w.Write(p.Resources.Count);
            foreach (var (a, b, c, d) in p.Resources) {
                w.Write(a ? 1 : 0);
                w.Write(b);
                w.Write((int)c);
                w.Write(d);
            }
        }
        w.Write(l.Count);
        foreach (var p in l) {
            w.Write(p == null ? 0 : 1);
            if (p == null) continue;
            w.Write(p.Blend | (p.Object ? 256 : 0) | p.Priority << 16);
            w.Write(p.TwoSided ? 1 : 0);
            ShaderProgram(p.Vertex);
            ShaderProgram(p.Pixel);
            w.Write(p.Stats.Length);
            foreach (var x in p.Stats) w.Write(x);
            w.Write(p.Globals.Count);
            foreach (var g in p.Globals) {
                w.Write(g.Length);
                foreach (var x in g) w.Write(x);
            }
            w.Write(p.Textures.Count);
            foreach (var (t, k, address) in p.Textures) {
                w.Write(t);
                w.Write(k);
                w.Write(address);
            }
        }
    }

    // Study: saves all the programs of a material, one per mesh type, with the list of what each one expects.
    public void StudyMeshes(string folder, string material) {
        Directory.CreateDirectory(folder);
        for (var x = game.LoadPackageObject<UMaterialInterface>(material); x != null;
            x = (x as UMaterialInstance)?.Parent?.Load<UMaterialInterface>())
            if (ForLow(x) is {} sm)
                foreach (var m in ((FMaterialShaderMapContent)sm.Content).OrderedMeshShaderMaps)
                    for (var i = 0; i < m.Shaders.Length; i++) {
                        var n = $"{x.Name}_{m.VertexFactoryTypeName.Hash:X16}_{m.ShaderTypes[i].Hash:X16}";
                        var h = m.Shaders[i];
                        if (Assemble(sm.ResourceHash!.ToString()!, h) is not {} q) {
                            Console.WriteLine(n + " without code");
                            continue;
                        }
                        File.WriteAllBytes(Path.Combine(folder, n + ".dxbc"), q.Code);
                        Console.WriteLine(
                            $"{n}\n   blocks {string.Join(" ", h.UniformBufferParameters.Select((b, k) => b.BaseIndex + ":" + h.UniformBufferParameterStructs[k].Hash.ToString("X16")))} mat {string.Join(" ", h.ParameterMapInfo.UniformBuffers.Select(b => b.BaseIndex))} loose {string.Join(" ", h.ParameterMapInfo.LooseParameterBuffers.Select(b => b.BaseIndex))}\n   resources {string.Join(" ", q.Resources.Select(r => (r.Sample ? "s" : "t") + r.Pos + ":" + r.From + "." + r.Index))}");
                    }
    }

    // Study: saves the programs and a summary of each paint in the list.
    public void RunStudy(string folder, IEnumerable<string> list) {
        Directory.CreateDirectory(folder);
        using var f = new StreamWriter(Path.Combine(folder, "list.txt"));
        var n = 0;
        foreach (var m in list)
            try {
                if (Read(m) is not {} p) {
                    f.WriteLine("NOTHING\t" + m);
                    continue;
                }
                foreach (var (s, q) in new[] { ("v", p.Vertex), ("p", p.Pixel) }) {
                    var h = Convert.ToHexString(System.Security.Cryptography.SHA1.HashData(q.Code))[..12];
                    var file = Path.Combine(folder, h + "." + s);
                    if (!File.Exists(file)) File.WriteAllBytes(file, q.Code);
                    f.WriteLine(
                        $"{s}\t{h}\t{string.Join(" ", q.Blocks.Select(b => b.Pos + ":" + b.Type))}\t{string.Join(" ", q.Resources.Select(r => (r.Sample ? "s" : "t") + r.Pos + ":" + r.From + "." + r.Index))}\t{p.Blend} {p.TwoSided} {p.Textures.Count}\t{m}");
                }
                n++;
            } catch (Exception e) { f.WriteLine($"FAILED\t{m}\t{e.Message}"); }
        Console.WriteLine($"{n} paints");
        foreach (var (k, v) in Notices.OrderByDescending(q => q.Value)) Console.WriteLine($"{v}\t{k}");
    }
}
