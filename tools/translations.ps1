# What is still in English in each language of the interface: tools/translations.ps1 [language]
# It compares the texts inside tr(), trCount(), trPlural() and trLater() with src/game/ui/locales, and prints the lines that are missing ready to be
# filled in and pasted there. Nothing fails because of them: an untranslated text shows in English. See docs/TRANSLATING.md.
param([string]$Language)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$root = Split-Path $PSScriptRoot
$string = '"((?:[^"\\]|\\.)*)"'

$catalogs = [ordered]@{}
foreach ($f in Get-ChildItem "$root\src\game\ui\locales\*.inc" | Sort-Object Name) {
    $keys = [Collections.Generic.Dictionary[string, bool]]::new([StringComparer]::Ordinal)
    foreach ($m in [regex]::Matches([IO.File]::ReadAllText($f.FullName), "(?m)^\{$string, ")) { $keys[$m.Groups[1].Value] = $true }
    $catalogs[$f.BaseName] = $keys
}
if ($Language -and !$catalogs.Contains($Language)) { throw "There is no $Language.inc. There are: $($catalogs.Keys -join ', ')" }

# each English text, and the first place that uses it
$texts = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
$singular = @{}  # of each plural: a language that has the first and not the second has no plural
$isPlural = $false
$token = [regex]"//[^\r\n]*|$string|'(?:[^'\\\r\n]|\\.)'|\btr(?:Count|Later|Plural)?\(|[()]"
foreach ($f in Get-ChildItem "$root\src" -Recurse -Include *.cpp, *.h | Sort-Object FullName) {
    $code = [IO.File]::ReadAllText($f.FullName)
    if ($code -notmatch '\btr(Count|Later|Plural)?\(') { continue }
    $depth = 0; $inside = [Collections.Generic.Stack[int]]::new()  # the parentheses that are open, and those of a tr among them
    foreach ($m in $token.Matches($code)) {
        $v = $m.Value
        if ($v.StartsWith('tr')) { $depth++; $inside.Push($depth); $isPlural = $v -eq 'trPlural(' }
        elseif ($v -eq '(') { $depth++ }
        elseif ($v -eq ')') {
            if ($inside.Count -and $inside.Peek() -eq $depth) { [void]$inside.Pop() }
            $depth--
        }
        elseif ($v[0] -eq '"' -and $inside.Count) {
            $key = $m.Groups[1].Value
            if ($key -match '[A-Za-z]{2}' -and !$texts.Contains($key)) {
                $line = $code.Substring(0, $m.Index).Split("`n").Count
                if ($isPlural) { $singular[$key + $(if ($key -cmatch '[A-Z]$') { 'S' } else { 's' })] = $key }
                $texts[$key] = "$($f.FullName.Substring($root.Length + 1).Replace('\', '/')):$line"
            }
        }
    }
}
foreach ($many in $singular.Keys) { $texts[$many] = $texts[$singular[$many]] }
# those that come from a table, which another language already has
foreach ($c in $catalogs.Keys) { foreach ($key in $catalogs[$c].Keys) { if (!$texts.Contains($key)) { $texts[$key] = "$c.inc" } } }

$report = [Collections.Generic.List[string]]::new()
foreach ($c in $catalogs.Keys) {
    if ($Language -and $c -ne $Language) { continue }
    $missing = @($texts.Keys | Where-Object { !$catalogs[$c].ContainsKey($_) -and !($singular.ContainsKey($_) -and $catalogs[$c].ContainsKey($singular[$_])) })
    $report.Add("## $($c): $($missing.Count) of $($texts.Count) texts missing")
    if (!$missing) { $report.Add(''); continue }
    $report.Add("Translate the empty texts and paste them at the end of ``src/game/ui/locales/$c.inc``:")
    $report.Add('```cpp')
    $from = ''
    foreach ($key in $missing) {
        if ($texts[$key] -ne $from) { $from = $texts[$key]; $report.Add("// $from") }
        $report.Add("{`"$key`", `"`"},")
    }
    $report.Add('```')
    $report.Add('')
}
$report
# on GitHub, on the page of the check
if ($env:GITHUB_STEP_SUMMARY) {
    [IO.File]::AppendAllText($env:GITHUB_STEP_SUMMARY, "# What is left to translate`n`n" + ($report -join "`n") + "`n", [Text.UTF8Encoding]::new($false))
}
