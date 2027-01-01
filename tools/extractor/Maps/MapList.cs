// The maps of the game, from maps.txt, which the application reads too.
static class MapList {
    // File: how the files call it. Loading: the picture seen while it opens.
    public sealed record Info(string File, string Name, string? Loading);

    public static readonly Info[] All = Read();

    static Info[] Read() {
        using var text = new StreamReader(typeof(MapList).Assembly.GetManifestResourceStream("maps.txt")!);
        return [.. text.ReadToEnd().Split('\n').Select(l => l.Trim().Split(' ')).Where(l => l.Length > 2 && !l[0].StartsWith('#'))
            .Select(l => new Info(l[0], l[1], l[2] == "-" ? null : l[2]))];
    }
}
