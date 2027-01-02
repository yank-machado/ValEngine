using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

// The program the game paints a surface of the scenery with on Low, rewritten as HLSL for the scene of the application. Code: the body of a
// function that leaves the color in o0. Numbers: the constants of the material, four by four, and after them those of its collections.
// Textures: what goes in each place, with how it repeats, as in the paints. More: it reads more than the first layer of coordinates.
// Own: where in the numbers the nine of each piece begin (its CustomPrimitiveData), or -1. Lives: the numbers at each step of the life of
// what the piece belongs to, from broken to whole. Since: the number that takes the moment it broke, or -1.
sealed record SceneryProgram(string Code, float[] Numbers, List<(int Texture, int Type)> Textures, List<int> Samplers, bool More) {
    public int Blend;  // as in the paints: 2 translucent, 3 added
    public int Own = -1, Since = -1;
    public float[][] Lives = [];
    public Func<Dictionary<string, float>, Dictionary<string, CUE4Parse.UE4.Objects.Core.Math.FLinearColor>, float[]>? Rebuild;  // of the material alone
}

// The materials of the scenery have hundreds of switches, and a formula written by hand for each kind of them was always behind the game: what
// it did not know came out with the wrong color. Here the compiled program itself is followed, one instruction at a time. What it takes from the
// engine is in names the scene fills in: view, place, sunlight, baked, m, tp#, cp#, sp# and q (src/engine/render/scene_program.h).
sealed partial class SceneryPrograms(CUE4Parse.FileProvider.DefaultFileProvider game, Materials mats) {
    const ulong Model = 0x7E6253DCC60D6EBB;  // FLocalVertexFactory
    static readonly ulong[] Stages = [0xFFD03F999D3BE750, .. Paints.PixelStage];  // main pass: with the baked light; the others, for what has no light
    readonly Paints paints = new(game, mats);
    public readonly SortedDictionary<string, int> Notices = [];
    public IEnumerable<KeyValuePair<string, int>> AllNotices => Notices.Concat(paints.Notices);

    sealed class UnknownException(string what) : Exception(what);

    public SceneryProgram? Read(string name) {
        try {
            if (paints.Read(name, Model, rigid: false, pixelOnly: Stages) is not {} p) return null;
            return Write(p, name) with { Blend = p.Blend };
        } catch (Exception e) when (e is UnknownException or NotSupportedException) {
            var k = "program not rewritten: " + e.Message;
            Notices[k] = Notices.GetValueOrDefault(k) + 1;
            return null;
        }
    }

    SceneryProgram Write(Paint p, string name) {
        var all = Disassemble(p.Pixel.Code).Split('\n').Select(l => l.Trim()).ToList();
        var numbers = new List<float>(p.Stats);
        while (numbers.Count % 4 != 0) numbers.Add(0);
        var globals = new List<int>();
        foreach (var g in p.Globals) {
            globals.Add(numbers.Count / 4);
            numbers.AddRange(g);
            while (numbers.Count % 4 != 0) numbers.Add(0);
        }
        var (own, usesOwn) = (numbers.Count / 4, false);
        numbers.AddRange(new float[12]);
        var computed = Computed(p.Vertex);
        var inputs = new Dictionary<int, string>();
        foreach (var l in all.SkipWhile(l => !l.StartsWith("// Input signature")).TakeWhile(l => !l.StartsWith("// Output signature")))
            if (InputLine().Match(l) is { Success: true } q)
                inputs[int.Parse(q.Groups[3].Value)] = q.Groups[1].Value + q.Groups[2].Value;
        var textures = new List<(int, int)>();
        var samplers = new List<int>();
        var tex = new Dictionary<int, string>();
        var sam = new Dictionary<int, string>();
        foreach (var (isSampler, pos, from, item) in p.Pixel.Resources) {
            var ofMaterial = from == Paints.Block.Material;
            if (isSampler) {
                var ofCamera = from == Paints.Block.Camera && item < 2;  // shared by many: the first repeats, the second does not
                if (!ofMaterial && !ofCamera) {
                    sam[pos] = "s2";
                    continue;
                }
                var repeats = ofCamera ? item * 3 : item / 2 < p.Textures.Count ? p.Textures[item / 2].Address & 31 : item == p.Textures.Count * 2 + 1 ? 3 : 0;
                if (!samplers.Contains(repeats)) samplers.Add(repeats);
                sam[pos] = "sp" + samplers.IndexOf(repeats);
            } else if (ofMaterial && item / 2 < p.Textures.Count) {
                var (id, type, _) = p.Textures[item / 2];
                if (id < 0) throw new UnknownException("a texture that was not read");
                if (type > 1) throw new UnknownException("a texture of kind " + type);
                tex[pos] = (type == 1 ? "cp" : "tp") + textures.Count;
                textures.Add((id, type));
            } else if (from == Paints.Block.BakedImages)
                tex[pos] = item == 2 ? "tTo" : "tLight";
        }
        if (textures.Count > 12) throw new UnknownException("too many textures");
        if (samplers.Count > 8) throw new UnknownException("too many samplers");
        var blocks = p.Pixel.Blocks.ToDictionary(b => b.Pos, b => b.Type);
        var code = new StringBuilder();
        var more = false;
        var registers = 0;

        string Constant(int block, int line, string swizzle) {
            if (!blocks.TryGetValue(block, out var type)) throw new UnknownException("constants without an owner");
            switch (type) {
                case Paints.Block.Camera:
                    return $"asuint(view[{line}]).{swizzle}";
                case Paints.Block.Material:
                    return line * 4 < p.Stats.Length ? $"asuint(m[{line}]).{swizzle}" : throw new UnknownException("a number out of the material");
                case Paints.Block.Piece when line is > 0 and < 10 or 23 or 29 or 30:
                    return $"asuint(place[{line}]).{swizzle}";
                case Paints.Block.Piece when line is >= 39 and < 42:
                    usesOwn = true;
                    return $"asuint(m[{own + line - 39}]).{swizzle}";
                case Paints.Block.Sun when line < 2:
                    return $"asuint(sunlight[{line}]).{swizzle}";
                case Paints.Block.Baked:
                    return $"asuint(baked[{line}]).{swizzle}";
                case >= Paints.Block.Global and < Paints.Block.Ribbon when type - Paints.Block.Global < globals.Count:
                    return $"asuint(m[{globals[type - Paints.Block.Global] + line}]).{swizzle}";
                default:
                    throw new UnknownException($"constants of {type}, line {line}");
            }
        }
        string Input(int register, string swizzle) {
            var s = inputs.GetValueOrDefault(register) ?? throw new UnknownException("input without a name");
            foreach (var c in swizzle)
                if (computed.Contains(s + c)) throw new UnknownException("coordinates that its vertex program computes");
            if (s == "TEXCOORD0" && swizzle.IndexOfAny(['z', 'w']) >= 0 || s is "TEXCOORD1" or "TEXCOORD10" or "TEXCOORD11") more = true;
            return s switch { "COLOR0" => "asuint(q.color)", "COLOR1" => "uint4(0, 0, 0, 0)", "TEXCOORD0" => "asuint(q.uv01)",
                "TEXCOORD1" => "asuint(q.uv23)", "TEXCOORD4" => "asuint(q.baked)", "TEXCOORD7" => "uint4(0, 0, 0, 0x3f800000)",
                "TEXCOORD8" or "TEXCOORD9" => "asuint(q.world)", "TEXCOORD10" => "asuint(q.tangent)", "TEXCOORD11" => "asuint(q.normal)",
                "SV_Position0" => "asuint(q.at)", "SV_IsFrontFace0" => "q.front.xxxx", _ => throw new UnknownException("input " + s) } + "." + swizzle;
        }
        // an operand for these positions of the result, as bits
        string Bits(string o, string at) {
            if (o.StartsWith("l(")) {
                var v = o[2..^1].Split(',').Select(q => q.Trim()).ToArray();
                string One(string q) => q.StartsWith("0x") ? q + "u" : int.TryParse(q, out var i) ? $"{(uint)i}u" : throw new UnknownException("number " + q);
                return v.Length == 1 ? at.Length == 1 ? One(v[0]) : $"({One(v[0])}).{new string('x', at.Length)}"
                    : at.Length == 1 ? One(v["xyzw".IndexOf(at[0])]) : $"uint{at.Length}({string.Join(", ", at.Select(c => One(v["xyzw".IndexOf(c)])))})";
            }
            var m = Operand().Match(o);
            if (!m.Success) throw new UnknownException("operand " + o);
            var swizzle = m.Groups[4].Value;
            swizzle = swizzle.Length == 1 ? new string(swizzle[0], at.Length) : string.Concat(at.Select(c => swizzle["xyzw".IndexOf(c)]));
            var n = int.Parse(m.Groups[2].Value);
            return m.Groups[1].Value switch { "r" => $"r{n}.{swizzle}", "v" => Input(n, swizzle),
                _ => m.Groups[3].Success ? Constant(n, int.Parse(m.Groups[3].Value), swizzle) : throw new UnknownException("operand " + o) };
        }
        // the same, as numbers: with its sign
        string Number(string o, string at) {
            var (minus, size) = (o.StartsWith('-'), false);
            if (minus) o = o[1..];
            if (o.StartsWith('|')) (size, o) = (true, o.Trim('|'));
            var r = $"asfloat({Bits(o, at)})";
            if (size) r = $"abs({r})";
            return minus ? $"(-{r})" : r;
        }
        string Whole(string o, string at) => o.StartsWith('-') ? $"(-asint({Bits(o[1..], at)}))" : $"asint({Bits(o, at)})";

        foreach (var line in all.SkipWhile(l => !l.StartsWith("ps_")).Skip(1)) {
            if (line == "" || line.StartsWith("//")) continue;
            var space = line.IndexOf(' ');
            var op = space < 0 ? line : line[..space];
            var a = space < 0 ? [] : Split(line[(space + 1)..]);
            if (op.StartsWith("dcl_")) {
                if (op == "dcl_temps") registers = int.Parse(a[0]);
                else if (op is "dcl_indexableTemp" or "dcl_immediateConstantBuffer") throw new UnknownException("tables");
                continue;
            }
            var cut = op.EndsWith("_sat");
            if (cut) op = op[..^4];
            var (to, at) = a.Length > 0 && a[0].LastIndexOf('.') is > 0 and var dot && !a[0].Contains('[') ? (a[0], a[0][(dot + 1)..]) : ("", "");
            void Put(string value) => code.Append(to).Append(" = asuint(").Append(cut ? $"saturate({value})" : value).Append(");\n");
            string F(int i) => Number(a[i], at);
            string I(int i) => Whole(a[i], at);
            string U(int i) => Bits(a[i], at);
            var wide = at.Length == 1 ? "" : at.Length.ToString();
            void Test(string value) => code.Append($"{to} = ({value}) ? (0xffffffffu).{new string('x', at.Length)} : (0u).{new string('x', at.Length)};\n");
            string Picture(int i, out string swizzle) {
                var q = a[i].Split('.');
                swizzle = string.Concat(at.Select(c => q[1]["xyzw".IndexOf(c)]));
                return tex.GetValueOrDefault(int.Parse(q[0][1..])) ?? throw new UnknownException("a texture of the engine");
            }
            string Filter(int i) => sam.GetValueOrDefault(int.Parse(a[i][1..])) ?? throw new UnknownException("a sampler of the engine");
            var kind = op.IndexOf('(') is > 0 and var k ? op[..k] : op;
            switch (kind.Replace("_indexable", "")) {
                case "mov": if (cut || a[1].StartsWith('-') || a[1].StartsWith('|')) Put(F(1)); else code.Append($"{to} = {U(1)};\n"); break;
                case "movc": Put($"({U(1)} != 0) ? {F(2)} : {F(3)}"); break;
                case "add": Put($"{F(1)} + {F(2)}"); break;
                case "mul": Put($"{F(1)} * {F(2)}"); break;
                case "mad": Put($"{F(1)} * {F(2)} + {F(3)}"); break;
                case "div": Put($"{F(1)} / {F(2)}"); break;
                case "min": Put($"min({F(1)}, {F(2)})"); break;
                case "max": Put($"max({F(1)}, {F(2)})"); break;
                case "dp2": Put($"dot({Number(a[1], "xy")}, {Number(a[2], "xy")}).{new string('x', at.Length)}"); break;
                case "dp3": Put($"dot({Number(a[1], "xyz")}, {Number(a[2], "xyz")}).{new string('x', at.Length)}"); break;
                case "dp4": Put($"dot({Number(a[1], "xyzw")}, {Number(a[2], "xyzw")}).{new string('x', at.Length)}"); break;
                case "exp": Put($"exp2({F(1)})"); break;
                case "log": Put($"log2({F(1)})"); break;
                case "sqrt": Put($"sqrt({F(1)})"); break;
                case "rsq": Put($"rsqrt({F(1)})"); break;
                case "rcp": Put($"rcp({F(1)})"); break;
                case "frc": Put($"frac({F(1)})"); break;
                case "round_ni": Put($"floor({F(1)})"); break;
                case "round_pi": Put($"ceil({F(1)})"); break;
                case "round_ne": Put($"round({F(1)})"); break;
                case "round_z": Put($"trunc({F(1)})"); break;
                case "deriv_rtx" or "deriv_rtx_coarse" or "deriv_rtx_fine": Put($"ddx({F(1)})"); break;
                case "deriv_rty" or "deriv_rty_coarse" or "deriv_rty_fine": Put($"ddy({F(1)})"); break;
                case "ge": Test($"{F(1)} >= {F(2)}"); break;
                case "lt": Test($"{F(1)} < {F(2)}"); break;
                case "eq": Test($"{F(1)} == {F(2)}"); break;
                case "ne": Test($"{F(1)} != {F(2)}"); break;
                case "ige": Test($"{I(1)} >= {I(2)}"); break;
                case "ilt": Test($"{I(1)} < {I(2)}"); break;
                case "ieq": Test($"{I(1)} == {I(2)}"); break;
                case "ine": Test($"{I(1)} != {I(2)}"); break;
                case "uge": Test($"{U(1)} >= {U(2)}"); break;
                case "ult": Test($"{U(1)} < {U(2)}"); break;
                case "and": code.Append($"{to} = {U(1)} & {U(2)};\n"); break;
                case "or": code.Append($"{to} = {U(1)} | {U(2)};\n"); break;
                case "xor": code.Append($"{to} = {U(1)} ^ {U(2)};\n"); break;
                case "not": code.Append($"{to} = ~{U(1)};\n"); break;
                case "iadd": Put($"{I(1)} + {I(2)}"); break;
                case "imad": Put($"{I(1)} * {I(2)} + {I(3)}"); break;
                case "imax": Put($"max({I(1)}, {I(2)})"); break;
                case "imin": Put($"min({I(1)}, {I(2)})"); break;
                case "ishl": code.Append($"{to} = {U(1)} << {U(2)};\n"); break;
                case "ushr": code.Append($"{to} = {U(1)} >> {U(2)};\n"); break;
                case "itof": Put($"(float{wide}){I(1)}"); break;
                case "utof": Put($"(float{wide}){U(1)}"); break;
                case "ftoi": Put($"(int{wide}){F(1)}"); break;
                case "ftou": Put($"(uint{wide}){F(1)}"); break;
                case "sincos": {
                    var size = (a[0] != "null" ? a[0] : a[1]).Split('.')[1];
                    code.Append($"{{ float4 w = 0; w.{size} = {Number(a[2], size)};\n");
                    if (a[0] != "null") code.Append($"{a[0]} = asuint(sin(w.{a[0].Split('.')[1]}));\n");
                    if (a[1] != "null") code.Append($"{a[1]} = asuint(cos(w.{a[1].Split('.')[1]}));\n");
                    code.Append("}\n");
                    break;
                }
                case "sample" or "sample_b" or "sample_l" or "sample_d": {
                    var t = Picture(2, out var swizzle);
                    var (what, where) = (kind.Replace("_indexable", ""), Number(a[1], t[0] == 'c' ? "xyz" : "xy"));
                    var rest = what == "sample_b" ? ", " + Number(a[4], "x") : what == "sample_l" ? ", " + Number(a[4], "x")
                        : what == "sample_d" ? $", {Number(a[4], t[0] == 'c' ? "xyz" : "xy")}, {Number(a[5], t[0] == 'c' ? "xyz" : "xy")}" : "";
                    Put($"{t}.Sample{what switch { "sample_b" => "Bias", "sample_l" => "Level", "sample_d" => "Grad", _ => "" }}({Filter(3)}, {where}{rest}).{swizzle}");
                    break;
                }
                case "if_nz": code.Append($"if ({Bits(a[0], "x")} != 0) {{\n"); break;
                case "if_z": code.Append($"if ({Bits(a[0], "x")} == 0) {{\n"); break;
                case "else": code.Append("} else {\n"); break;
                case "endif": code.Append("}\n"); break;
                case "discard_nz": code.Append($"if ({Bits(a[0], "x")} != 0) gone = true;\n"); break;
                case "discard_z": code.Append($"if ({Bits(a[0], "x")} == 0) gone = true;\n"); break;
                case "ret": break;
                default: throw new UnknownException("instruction " + op);
            }
        }
        var start = string.Concat(Enumerable.Range(0, registers).Select(i => $"uint4 r{i} = 0;\n"));
        if (Environment.GetEnvironmentVariable("EXTRACTOR_DUMP") is {} dump)
            File.WriteAllText(Path.Combine(dump, $"{name.Split('.')[0].Replace('/', '+')[6..]}.hlsl"), start + code + "\n//" + string.Join(" ", p.Stats) + "\n//" + string.Join(" ", textures));
        return new SceneryProgram(start + code, [.. numbers], textures, samplers, more) { Own = usesOwn ? own * 4 : -1, Rebuild = p.Rebuild };
    }

    // What a vertex program leaves in its coordinates, and is not what the model brings there: "TEXCOORD1x".
    static HashSet<string> Computed(ShaderProgram vertex) {
        var all = Disassemble(vertex.Code).Split('\n').Select(l => l.Trim()).ToList();
        var outputs = new Dictionary<string, string>();
        foreach (var l in all.SkipWhile(l => !l.StartsWith("// Output signature")).TakeWhile(l => !l.StartsWith("vs_")))
            if (InputLine().Match(l) is { Success: true } q && q.Groups[1].Value == "TEXCOORD" && q.Groups[2].Value is "0" or "1")
                outputs["o" + q.Groups[3].Value] = q.Groups[1].Value + q.Groups[2].Value;
        var coordinates = vertex.Resources.Where(r => !r.Sample && r.From == Paints.Block.Vertices && r.Index == 0).Select(r => "t" + r.Pos).ToHashSet();
        var (plain, r) = (new HashSet<string>(), new HashSet<string>());
        foreach (var l in all.Where(l => l.Length > 0 && !l.StartsWith("//") && !l.StartsWith("dcl"))) {
            var at = l.IndexOf(' ');
            if (at < 0) continue;
            var a = Split(Regex.Replace(l[(at + 1)..], @"^(\[[^\]]*\]|\([a-z]+\))+\s*", "").Trim());
            if (a[0].Split('.') is not [var to, var mask] || to[0] is not ('r' or 'o')) continue;
            var loads = l.StartsWith("ld") && coordinates.Contains(a[2].Split('.')[0]);
            var from = (l.StartsWith("mov ") || l.StartsWith("mov [")) && a[1][0] is 'r' or 'o' ? a[1].Split('.') : [];
            for (var i = 0; i < mask.Length; i++) {
                var same = loads || from is [var source, var swizzle] && plain.Contains(source + "." + swizzle[swizzle.Length == 1 ? 0 : "xyzw".IndexOf(mask[i])]);
                if (same) plain.Add(to + "." + mask[i]);
                else plain.Remove(to + "." + mask[i]);
                if (!outputs.TryGetValue(to, out var name)) continue;
                if (same) r.Remove(name + mask[i]);
                else r.Add(name + mask[i]);
            }
        }
        return r;
    }

    // the operands, by the commas that are not inside a parenthesis
    static string[] Split(string s) {
        var r = new List<string>();
        var (deep, from) = (0, 0);
        for (var i = 0; i < s.Length; i++)
            if (s[i] is '(' or '[') deep++;
            else if (s[i] is ')' or ']') deep--;
            else if (s[i] == ',' && deep == 0) {
                r.Add(s[from..i].Trim());
                from = i + 1;
            }
        r.Add(s[from..].Trim());
        return [.. r];
    }

    [GeneratedRegex(@"^// (\w+)\s+(\d+)\s+[xyzw]+\s+(\d+)\s")]
    private static partial Regex InputLine();
    [GeneratedRegex(@"^(r|v|cb)(\d+)(?:\[(\d+)\])?\.([xyzw]+)$")]
    private static partial Regex Operand();

    [DllImport("d3dcompiler_47.dll")]
    static extern int D3DDisassemble(byte[] code, nint size, uint flags, string? comments, out nint text);

    static string Disassemble(byte[] code) {
        const uint hexadecimal = 0x80;  // D3D_DISASM_PRINT_HEX_LITERALS: a number in decimals loses its last digits
        if (D3DDisassemble(code, code.Length, hexadecimal, null, out var blob) != 0) throw new UnknownException("not readable");
        var table = Marshal.ReadIntPtr(blob);
        var pointer = Marshal.GetDelegateForFunctionPointer<Pointer>(Marshal.ReadIntPtr(table, 3 * nint.Size));
        var release = Marshal.GetDelegateForFunctionPointer<Release>(Marshal.ReadIntPtr(table, 2 * nint.Size));
        try { return Marshal.PtrToStringAnsi(pointer(blob)) ?? ""; } finally { release(blob); }
    }
    delegate nint Pointer(nint self);
    delegate uint Release(nint self);
}
