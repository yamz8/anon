# anon

![anon showing the tags of a synthetic CT study and what will happen to each](docs/screenshot.png)

anon removes protected health information (PHI) from DICOM files before they
are shared. Open a file or a folder, see every tag and what will happen to it,
adjust anything you like, and press Space. anon writes anonymized copies to a
separate folder and never touches the originals.

> [!WARNING]
> **anon is not a certified de-identification tool.** It applies the DICOM
> PS3.15 Basic Application Level Confidentiality Profile to the tags it knows,
> but it cannot see text burned into the pixels, it does not interpret free text
> inside structured reports, it keeps free-text attributes the profile doesn't
> list (such as Document Title), and it can't know what vendor-specific
> attributes your data holds. **You must verify the output
> yourself** before sharing it, and follow your institution's rules for
> releasing patient data.

## What it does

- Reads DICOM Part 10 files in little endian, with a small C++ reader and
  writer of its own. Compressed files (JPEG, JPEG 2000, RLE, and the rest of
  the encapsulated syntaxes) have their tags anonymized and their pixel data
  copied through unchanged. Big endian and deflated files are listed with
  their transfer syntax as unsupported, never skipped silently.
- Shows a tag table with each tag's name, original value, action (Keep,
  Remove, Replace, or Hash), and new value. PHI tags are marked in red with a
  stripe, and a diff view lists only what changes.
- Follows PS3.15 by default, with an action for every attribute in the 2026d
  edition of Table E.1-1: names and IDs emptied, identifying attributes
  removed, private tags removed, UIDs replaced, and the de-identification
  recorded in the file (`PatientIdentityRemoved`, `DeidentificationMethod`,
  and its code sequence). Any date or person name the profile's list doesn't
  name is removed too, and so are retired curves (group 50xx).
- Dates can follow the profile (removed or emptied), be kept, or be shifted by
  one random offset per patient, so intervals between studies survive but the
  real dates don't. Keep and shift follow the attributes PS3.15's longitudinal
  options actually list. A birth date is not one of them, so it is still
  emptied, and a birth time the profile removes is still removed. Times of day
  that the option does list are left as they were, so a study that runs past
  midnight keeps its interval.
- UIDs are remapped consistently across a whole run, so a series stays a
  series and references between instances still resolve. New UIDs use the
  `2.25.` root, derived from a secret made for each run.
- Warns when the pixels may show patient details: `BurnedInAnnotation` is YES,
  or the image is ultrasound, secondary capture, or photographic. Those files
  are never called clean; their `PatientIdentityRemoved` is set to NO.
- Writes each output file atomically into a separate folder, named by its new
  SOP Instance UID so no original filename (which often holds a name) leaks.
  It refuses an output folder that is, contains, or sits inside the input
  folder, and one that isn't empty, since each run makes new UIDs and two
  runs' copies of a study wouldn't match.
- Writes an audit JSON mapping original UIDs to new ones, with per-patient
  date offsets keyed by the original patient id, to a location you choose
  outside the output folder. The audit re-identifies the data: keep it private.
- Saves and loads your choices as a profile (JSON).

## Install

On Omarchy:

```sh
bin/install
```

This builds the app and installs it as a package, so Anon shows up in the app
launcher (Super + Space). anon needs Qt 6 (base, declarative, wayland) and
xdg-desktop-portal, which Omarchy has.

## Using it

Open a DICOM file or folder, check the table, and press Space. anon asks for an
output folder, then where to save the audit file, and writes the copies.

| Key | Does |
| --- | --- |
| Space | Anonymize: choose an output folder and an audit file |
| Tab | Switch between the tag table and the diff |
| ↑ ↓, PgUp PgDn, Home End | Select a tag |
| K | Keep the selected tag |
| R | Replace it (empty, or the profile's dummy value) |
| E, Enter | Replace it with text you type |
| H | Hash it into a consistent `ANON…` pseudonym, or a new UID for UID tags |
| X, Delete | Remove it |
| Backspace | Return it to the profile's action |
| D | Cycle dates: remove, shift, keep |
| U | Toggle UID remapping |
| P | Toggle removing private tags |
| [ ] | Previous or next file |
| Ctrl+O, Ctrl+Shift+O | Open a file or a folder |
| Ctrl+L, Ctrl+S | Load or save a profile |
| Ctrl+Z, Ctrl+Shift+Z | Undo or redo |
| ? | Show every shortcut |
| Q | Quit (asks first when work hasn't been exported) |

Hashing a date, number, or sequence has no meaning, so it empties the value
instead.

## Command line

No command needs a display. Each takes `--json`, exits 0 on success and 1 on
failure, and writes errors to stderr.

```sh
anon check <file-or-folder> [--profile p.json] [--json]
anon run <input> <output-folder> [--profile p.json] [--audit audit.json] [--json]
anon skill install
anon open [path]
```

- `anon check` lists the tags that still hold PHI under the profile (tag,
  name, and reason, never the values) and exits 1 if it finds any, or if a file
  may have burned-in text. Pass the same profile you anonymized with. The
  default profile wants dates removed, so a file whose dates were only shifted
  still fails it. It recognizes anon's own output: `2.25.` UIDs, `ANON…`
  pseudonyms, and emptied values. A file that merely says its dates were
  shifted does not get a pass under the default profile. Devices issue `2.25.`
  UIDs too, so those only pass in a file that records its de-identification.
- `anon run` anonymizes into the output folder. Without `--audit`, the UID
  mapping is not saved.
- `anon skill install` installs a short skill so coding agents know how to use
  anon (`~/.agents/skills/anon`, linked into `~/.claude/skills`).

## Profiles

```json
{
  "format": "anon-profile",
  "version": 1,
  "dates": "shift",
  "remapUids": true,
  "removePrivate": true,
  "tags": {
    "(0010,0020)": { "action": "hash" },
    "(0010,0010)": { "action": "replace", "value": "SUBJECT 01" }
  }
}
```

`dates` is `clean`, `keep`, or `shift`. Tag actions are `keep`, `remove`,
`replace` (with an optional `value`), and `hash`. Replacement values must be
plain ASCII without backslashes and fit the tag's type (a date as
`YYYYMMDD`, a code string in capitals, and so on); a profile with any other
value is refused.
The tags anon writes to record the de-identification can't be changed.

## Languages

anon follows the language picked under Omarchy's Setup > Language, live. It
ships English, Danish, German, and Mexican Spanish; other languages fall back
to English.

## Development

```sh
bin/build              # qmake6 + make into build/anon
bin/test               # builds and runs the tests offscreen
bin/e2e                # runs anon over made-up files of every kind and checks the output
bin/update-dictionary  # refreshes src/dictionary.cpp from the DICOM standard
```

The tests generate synthetic DICOM files in temporary folders (no real patient
data, ever) and check tag removal, consistent UID remapping, consistent date
shifting, refusal of unsafe destinations, burned-in warnings, and that inputs
are left byte-for-byte unchanged.

`bin/e2e` goes further: it writes made-up files of every common modality and
object type (CT to RT plans, structured reports, segmentations, waveforms,
PDFs), every value representation, compressed and broken files, and checks
each output with two independent readers (pydicom and GDCM) for leftover
identifiers, broken references, changed pixels, and consistent date shifts.
Its first run installs those readers into `build/e2e-venv`.

## License

MIT. See [LICENSE](LICENSE).
