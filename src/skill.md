---
name: anon
description: |
  Remove protected health information (PHI) from DICOM files with anon before
  they are shared. Use for ANY request to anonymize, de-identify, or check
  DICOM files (.dcm, scanner exports, PACS downloads) for patient data.
---

# anon

anon writes anonymized copies of DICOM files into a separate folder and never
changes the originals. It follows the DICOM PS3.15 Basic Application Level
Confidentiality Profile. No command needs a display.

anon is not a certified de-identification tool. Say so when you report results,
and never tell the person that files are safe to share on anon's word alone.

## Workflow

1. Check first: `anon check <file-or-folder> --json` lists every tag that still
   holds PHI (tag, name, reason; never the values) and exits 1 if any is found.
2. Anonymize: `anon run <input> <output-folder> --audit <audit.json> --json`.
   - The output folder must be separate from the input and empty. Files are
     renamed to their new SOP Instance UID, so no original filename leaks.
   - The audit maps original UIDs to new ones. It re-identifies the data:
     keep it outside the output folder and never share it with the output.
   - `--profile p.json` changes the defaults (see below).
3. Verify: `anon check <output-folder> --json` should report nothing. A
   `burnedInRisk` count or a PixelData finding means the pixels may show
   patient details (ultrasound, secondary capture, BurnedInAnnotation YES).
   anon cannot clean pixels: tell the person to inspect those images.

Unsupported transfer syntaxes (compressed or big endian files) are reported as
errors per file, never skipped silently. Convert them to explicit VR little
endian first (for example with `gdcmconv --raw` or `dcmconv +te`).

## Profiles

```json
{
  "format": "anon-profile",
  "version": 1,
  "dates": "clean",
  "remapUids": true,
  "removePrivate": true,
  "tags": {
    "(0010,0020)": { "action": "hash" },
    "(0010,0010)": { "action": "replace", "value": "SUBJECT 01" }
  }
}
```

- `dates`: `clean` follows the profile, `keep` retains dates, `shift` moves all
  dates by one random offset per patient (intervals survive).
- `remapUids`: give study, series, and instance UIDs consistent new 2.25 UIDs.
- `tags` actions: `keep`, `remove`, `replace` (with `value`, or empty), `hash`
  (a consistent `ANON…` pseudonym, or a new UID for UI tags). A `value` must be
  plain ASCII without backslashes, or the profile is refused.

Every command takes `--json`, exits 0 on success and 1 on failure, and writes
errors to stderr. `anon <command> --help` lists a command's options.
