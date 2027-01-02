// Long sounds at a quarter of their size, in the format the audio of Windows plays by itself (MS ADPCM).
static class Adpcm {
    public const int Rate = 32000, Block = 128;  // samples of each block
    static readonly int[] First = [256, 512, 0, 192, 240, 460, 392], Second = [0, -256, 0, 64, 0, -208, -232];
    static readonly int[] Adapt = [230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230];

    public static byte[] Pack(short[] pcm, int channels, int rate) {
        var n = pcm.Length / channels;
        // whole blocks, so that it goes around without a gap
        var blocks = Math.Max(1, (int)Math.Round((double)n * Rate / rate / Block));
        var all = new short[channels][];
        for (var c = 0; c < channels; c++) all[c] = Stretch(pcm, c, channels, n, blocks * Block);
        var size = (7 + (Block - 2) / 2) * channels;
        var r = new byte[blocks * size];
        for (var b = 0; b < blocks; b++) PackBlock(all, b * Block, r.AsSpan(b * size, size));
        return r;
    }

    // Another rate, as if the sound went around: what comes before its start is its end.
    static short[] Stretch(short[] pcm, int c, int channels, int n, int wanted) {
        const int taps = 32, phases = 512;
        var step = (double)n / wanted;
        var cut = Math.Min(1, 1 / step) * .95;
        var table = new float[(phases + 1) * taps];
        for (var p = 0; p <= phases; p++) {
            double sum = 0;
            for (var t = 0; t < taps; t++) {
                var x = t - (taps / 2 - 1) - (double)p / phases;
                var k = (Math.Abs(x) < 1e-9 ? cut : Math.Sin(Math.PI * x * cut) / (Math.PI * x)) * (.5 + .5 * Math.Cos(Math.PI * x / (taps / 2 + 1)));
                table[p * taps + t] = (float)k;
                sum += k;
            }
            for (var t = 0; t < taps; t++) table[p * taps + t] /= (float)sum;
        }
        var r = new short[wanted];
        for (var i = 0; i < wanted; i++) {
            var at = i * step;
            var whole = (int)at;
            var row = (int)((at - whole) * phases + .5) * taps;
            float y = 0;
            for (var t = 0; t < taps; t++) {
                var k = whole + t - (taps / 2 - 1);
                if (k < 0 || k >= n) k = (k % n + n) % n;
                y += pcm[k * channels + c] * table[row + t];
            }
            r[i] = (short)Math.Clamp(MathF.Round(y), -32768, 32767);
        }
        return r;
    }

    static void PackBlock(short[][] s, int at, Span<byte> to) {
        var channels = s.Length;
        Span<byte> nibbles = stackalloc byte[Block], best = stackalloc byte[Block];
        for (var c = 0; c < channels; c++) {
            var x = s[c].AsSpan(at, Block);
            long least = long.MaxValue;
            var (predictor, delta) = (0, 16);
            for (var p = 0; p < 7; p++) {
                // the first step, from how wrong the prediction starts
                long off = 0;
                for (var i = 2; i < 6; i++) off += Math.Abs(x[i] - (x[i - 1] * First[p] + x[i - 2] * Second[p] >> 8));
                var start = (int)Math.Clamp(off / 16, 16, 32767);
                var error = Try(x, p, start, nibbles);
                if (error >= least) continue;
                (least, predictor, delta) = (error, p, start);
                nibbles.CopyTo(best);
            }
            to[c] = (byte)predictor;
            Put(to, channels + c * 2, delta);
            Put(to, channels * 3 + c * 2, x[1]);
            Put(to, channels * 5 + c * 2, x[0]);
            for (var i = 2; i < Block; i++) {
                var k = (i - 2) * channels + c;
                to[channels * 7 + k / 2] |= (byte)(k % 2 == 0 ? best[i] << 4 : best[i]);
            }
        }
        static void Put(Span<byte> to, int at, int v) => (to[at], to[at + 1]) = ((byte)v, (byte)(v >> 8));
    }

    static long Try(ReadOnlySpan<short> x, int p, int delta, Span<byte> nibbles) {
        int one = x[1], two = x[0];
        long error = 0;
        for (var i = 2; i < Block; i++) {
            var guess = one * First[p] + two * Second[p] >> 8;
            var off = x[i] - guess;
            var q = Math.Clamp((off + (off >= 0 ? delta / 2 : -delta / 2)) / delta, -8, 7);
            var y = Math.Clamp(guess + q * delta, -32768, 32767);
            error += (long)(x[i] - y) * (x[i] - y);
            nibbles[i] = (byte)(q & 15);
            (two, one) = (one, y);
            delta = Math.Max(16, Adapt[q & 15] * delta >> 8);
        }
        return error;
    }
}
