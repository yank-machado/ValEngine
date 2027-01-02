# Translating

The interface is written in English. Each other language is one file in [`src/game/ui/locales`](../src/game/ui/locales), with
the English text on the left and the translated one on the right:

```cpp
{"PLAY", "JOGAR"},
```

Nobody has to translate everything. A text that a file does not have shows in English in the game.

| Language | File |
| --- | --- |
| Simplified Chinese | [`zh-CN.inc`](../src/game/ui/locales/zh-CN.inc) |
| Brazilian Portuguese | [`pt-BR.inc`](../src/game/ui/locales/pt-BR.inc) |
| Spanish | [`es.inc`](../src/game/ui/locales/es.inc) |
| French | [`fr.inc`](../src/game/ui/locales/fr.inc) |

## In the browser, without installing anything

You only need a GitHub account.

1. Open the latest run of [Check](https://github.com/koalabrezo/ValEngine/actions/workflows/check.yml) and go down to **What is left to translate**. Copy the
   lines of your language. Each `//` line says where the text is used.
2. Write the translation between the empty quotes: `{"ADD MAP", ""},` becomes `{"ADD MAP", "..."},`.
3. Open the file of the language in the table above, press the pencil (**Edit this file**) and paste the lines at the end. GitHub makes a copy of the
   project for you.
4. Press **Commit changes** and then **Propose changes** to open the pull request. The check builds the game, tests the file and says which line is wrong,
   if any. The first time, it waits for somebody of the project to let it run.

If that is too much, open an [issue](https://github.com/koalabrezo/ValEngine/issues) with the lines filled in, and somebody puts them in the file.

## Finding what is missing on your computer

```powershell
powershell -ExecutionPolicy Bypass -File tools/translations.ps1 fr
```

It reads the code and lists the texts that French does not have, with the file and the line that use each one, already in the
format of the locale file. Without a language it lists all of them. It needs neither VALORANT nor a build.

## Filling it in

1. Fill in the empty texts of the list.
2. Paste them at the end of the file of the language, before sending a pull request with only the translation.
3. If you can build the project, run `tools/dev.ps1 build` and `tools/dev.ps1 test`, and choose the language in
   **General → Language** to see how it fits. If you cannot, the check of the pull request does the tests.

Correcting a translation that is there is as welcome as a new one. The first versions of Portuguese, Spanish and French were not
reviewed by native speakers.

What has to stay as it is:

- The English text on the left, letter by letter: it is how the game finds the translation.
- `%d`, `%s`, `%.1f` and the like, in the same order. The game puts numbers and names there.
- What comes after `##`, file names such as `extraction.log`, and `\"`.
- The space at the beginning or at the end. Those texts are joined to another one: `" of "` becomes `3 of 10`.

Use the words of VALORANT in your language. When in doubt about what a text means, open the file and the line the list gives:
“plant the spike” is about the bomb of the game. Names of agents, weapons and maps stay as they are in the game.

A plural is a text of its own, such as `" path"` and `" paths"`. If the language has no plural, leave it out.

## Adding a language

1. Create `src/game/ui/locales/<code>.inc`, empty, and run `tools/translations.ps1 <code>`: it lists every text.
2. In `src/game/ui/language.h`, add the language at the end of `Language`, before `Count`.
3. In `src/game/ui/language.cpp`, add its file, its line in `locales` and its code in `languageFor`.

Languages written with the Latin alphabet of Western Europe work with the fonts there are. Another alphabet needs a font, as Chinese has in
`src/app/hud_style.cpp`.

## For those who write a feature

Write only the English, and put every text the player sees inside `tr()`. Do not translate it: the list shows it to whoever does.

| In the code | When |
| --- | --- |
| `tr("PLAY")` | any text |
| `trCount("%d left", n)` | a text with one number in it |
| `trPlural(" path", n)` | a word that changes with the number. Write the singular; English adds the “s” |
| `trLater("1ST PLACE")` | a text kept in a table or a variable, which goes through `tr()` only when it is drawn |

`tr(text)` with a variable works, but the list does not see what is in the variable. Mark the text with `trLater` where it is written.
To put a text in capitals, use `upperCase`, which knows the accents.
