# Checks anon's output for bin/e2e: parsing, leaks, references, pixels, dates.
# Usage: verify.py <clean|shift|keep> <run.json> <audit.json> [content-kept]
import sys, os, json, glob, datetime, struct, collections
import pydicom, gdcm
from pydicom import config
config.settings.reading_validation_mode = config.RAISE

mode, run_json, audit_json = sys.argv[1], sys.argv[2], sys.argv[3]
CONTENT_KEPT = len(sys.argv) > 4
run = json.load(open(run_json)); audit = json.load(open(audit_json))
problems = []
def bad(msg):
    problems.append(msg)

ALLOWED = {"SegmentLabel", "ContentLabel", "LongCodeValue", "DocumentTitle", "ContentDescription"}  # not in Table E.1-1
BURNED = {"mg/mg.dcm", "us/us_single.dcm", "us/us_multi.dcm", "sc/sc.dcm", "vl/photo.dcm", "doc/letter.dcm"}
BULK = ["PixelData", "FloatPixelData"]
inroot = audit["input"] + "/"

def walk(ds, path=()):
    for el in ds:
        p = path + (el.tag,)
        yield p, el
        if el.VR == "SQ":
            for i, it in enumerate(el.value):
                yield from walk(it, p + (("item", i),))

def lookup(ds, path):
    cur = ds
    for step in path:
        if isinstance(step, tuple):
            if step[1] >= len(cur): return None
            cur = cur[step[1]]
        else:
            if step not in cur: return None
            cur = cur[step].value if cur[step].VR == "SQ" else cur[step]
    return cur

def day(v):
    return datetime.date(int(v[:4]), int(v[4:6]), int(v[6:8]))

pairs = []
for f in run["files"]:
    if not f.get("output"):
        continue
    rel = f["input"][len(inroot):]
    pairs.append((rel, f["input"], f["output"]))

outs = {}
offsets = collections.defaultdict(set)
for rel, src, dst in pairs:
    raw = open(dst, "rb").read()
    # 1. Leak scan over every byte of the output.
    if b"9.7777" in raw:
        bad(f"{rel}: original UID root left in the bytes")
    # 2. Two independent parsers.
    try:
        ds = pydicom.dcmread(dst)
        for _ in ds.iterall(): pass
    except Exception as e:
        bad(f"{rel}: pydicom refuses output: {e}"); continue
    r = gdcm.Reader(); r.SetFileName(dst)
    # The compressed fixtures are not decodable images. gdcm may refuse them;
    # pydicom still has to parse the dataset, and the fragments must be intact.
    syntax = str(ds.file_meta.TransferSyntaxUID)
    compressed = syntax.startswith("1.2.840.10008.1.2.4") or syntax.startswith("1.2.840.10008.1.2.5")
    if not r.Read() and not compressed:
        bad(f"{rel}: gdcm refuses output")
    src_ds = pydicom.dcmread(src)
    outs[rel] = ds
    # 1b. Every element (meta included) that still holds a marker, except the
    # few labels PS3.15 keeps on purpose; then every byte occurrence must be
    # one of those, so nothing hides outside the parsed elements.
    allowed = 0
    for p, el in list(walk(ds.file_meta)) + list(walk(ds)):
        if el.VR in ("SQ",): continue
        v = el.value if isinstance(el.value, bytes) else str(el.value).encode("utf-8", "replace")
        if b"ZZQ" in v:
            if el.keyword in ALLOWED: allowed += v.count(b"ZZQ")
            else: bad(f"{rel}: {el.keyword or el.tag} keeps {v[:50]!r}")
    if raw.count(b"ZZQ") != allowed: bad(f"{rel}: {raw.count(b'ZZQ') - allowed} marker(s) outside parsed elements")
    # 3. Meta agrees with the dataset; transfer syntax unchanged.
    m = ds.file_meta
    if m.MediaStorageSOPInstanceUID != ds.SOPInstanceUID: bad(f"{rel}: meta instance UID differs")
    if m.MediaStorageSOPClassUID != ds.SOPClassUID: bad(f"{rel}: meta class UID differs")
    if m.TransferSyntaxUID != src_ds.file_meta.TransferSyntaxUID: bad(f"{rel}: transfer syntax changed")
    if m.ImplementationClassUID != "2.25.151464987344366010310561032049672268971": bad(f"{rel}: implementation class UID isn't anon's")
    for kw in ["SourceApplicationEntityTitle", "SendingApplicationEntityTitle", "ReceivingApplicationEntityTitle", "PrivateInformation", "PrivateInformationCreatorUID"]:
        if kw in m: bad(f"{rel}: meta keeps {kw}")
    if not os.path.basename(dst).startswith(ds.SOPInstanceUID): bad(f"{rel}: file name is not the new SOP UID")
    # 4. Group lengths, if kept, must be right (wrong ones break strict readers).
    for el in ds:
        if el.tag.element == 0 and el.tag.group != 2:
            bad(f"{rel}: keeps group length {el.tag}")
    # 5. Bulk data untouched.
    for kw in BULK:
        if kw in src_ds and (kw not in ds or ds[kw].value != src_ds[kw].value):
            bad(f"{rel}: {kw} changed or missing")
    if "WaveformSequence" in src_ds:
        if ds.WaveformSequence[0].WaveformData != src_ds.WaveformSequence[0].WaveformData: bad(f"{rel}: waveform changed")
    # 6. No private tags; de-identification recorded; burned-in flagged.
    if any(el.tag.is_private for _, el in walk(ds)): bad(f"{rel}: private tag left")
    if any(el.tag.group in range(0x5000, 0x5100) for el in ds): bad(f"{rel}: curve group left")
    if any(el.tag.group == 0x6000 and el.tag.element == 0x4000 for el in ds): bad(f"{rel}: overlay comment left")
    want_removed = "NO" if rel in BURNED else "YES"
    if ds.get("PatientIdentityRemoved") != want_removed: bad(f"{rel}: PatientIdentityRemoved={ds.get('PatientIdentityRemoved')} want {want_removed}")
    if "DeidentificationMethodCodeSequence" not in ds: bad(f"{rel}: no method code sequence")
    if "LongitudinalTemporalInformationModified" not in ds and mode == "shift": bad(f"{rel}: no LongitudinalTemporalInformationModified")
    if mode == "clean":
        for p, el in walk(ds):
            if el.VR not in ("UI", "SQ") and isinstance(el.value, (str, pydicom.valuerep.PersonName, list)) and any(y in str(el.value) for y in ("1937", "1938")):
                bad(f"{rel}: {el.keyword or el.tag} keeps a real date: {el.value}")
    # 7. Every UID is either a DICOM-defined one or a fresh 2.25 one.
    for p, el in walk(ds):
        if el.VR == "UI":
            for u in (el.value if isinstance(el.value, list) else [el.value]):
                if u and not (u.startswith("1.2.840.10008.") or u.startswith("2.25.")):
                    bad(f"{rel}: UID {el.keyword or el.tag}={u} kept")
    # 8. Dates: kept equal in keep mode, one offset per patient in shift mode.
    pid = src_ds.PatientID
    for p, el in walk(ds):
        if el.VR in ("DA", "DT") and el.value:
            orig = lookup(src_ds, p)
            if orig is None:
                bad(f"{rel}: date {el.keyword} appears that wasn't in the input"); continue
            if mode == "keep" and orig.value != el.value: bad(f"{rel}: {el.keyword} changed in keep mode")
            if mode == "shift":
                offsets[pid].add((day(el.value) - day(orig.value)).days)
                if el.VR == "DT" and orig.value[8:] != el.value[8:]: bad(f"{rel}: {el.keyword} time part changed {orig.value}->{el.value}")
    # 9. Burned-in risk is reported in the run summary for exactly these files.
print("files checked:", len(outs))

if mode == "shift":
    for pid, s in offsets.items():
        if len(s) != 1 or 0 in s: bad(f"patient {pid}: offsets {s}")
    print("date offsets per patient:", {k[:9]: v for k, v in offsets.items()})
    if len({next(iter(s)) for s in offsets.values()}) < 2: bad("both patients share one offset")

# 10. References resolve between outputs; series and study stay together.
sops = {d.SOPInstanceUID for d in outs.values()}
ct = [outs[f"ct/slice{i}.dcm"] for i in (1, 2, 3)]
if len({d.StudyInstanceUID for d in ct}) != 1 or len({d.SeriesInstanceUID for d in ct}) != 1: bad("CT series split")
ct_series = ct[0].SeriesInstanceUID
pa = [d for r, d in outs.items() if pydicom.dcmread(inroot + r).PatientID.startswith("ZZQ-A")]
if len({d.StudyInstanceUID for d in pa}) != 1: bad("patient A study split")
if len({d.FrameOfReferenceUID for d in pa if "FrameOfReferenceUID" in d}) != 1: bad("patient A frame of reference split")
dangling = 0; resolved = 0
for rel, ds in outs.items():
    for p, el in walk(ds):
        if el.keyword == "ReferencedSOPInstanceUID":
            # Study references (class 3.1.2.3.1) point at study UIDs, not files.
            if el.value in sops: resolved += 1
            elif el.value != ct[0].StudyInstanceUID and el.value != outs["vr/every_vr.dcm"].StudyInstanceUID:
                dangling += 1; bad(f"{rel}: reference {'/'.join(map(str,p))} -> {el.value} dangles")
        if el.keyword == "SeriesInstanceUID" and len(p) > 1 and el.value != ct_series:
            bad(f"{rel}: nested series reference {el.value} isn't the CT series")
        if el.keyword in ("ReferencedFrameOfReferenceUID", "FrameOfReferenceUID") and len(p) > 1 and el.value != ct[0].FrameOfReferenceUID:
            bad(f"{rel}: nested frame of reference doesn't match")
print("references resolved:", resolved, "dangling:", dangling)

# 11. Clinical content anon must keep.
keep = {
    "rt/rtstruct.dcm": ["ROIContourSequence", "StructureSetROISequence", "RTROIObservationsSequence", "StructureSetLabel"],
    "rt/rtplan.dcm": ["RTPlanLabel", "ReferencedStructureSetSequence"],
    "rt/rtdose.dcm": ["DoseGridScaling", "GridFrameOffsetVector", "FrameIncrementPointer", "ReferencedRTPlanSequence"],
    "seg/seg.dcm": ["SegmentSequence", "PerFrameFunctionalGroupsSequence", "SharedFunctionalGroupsSequence", "SegmentationType"],
    "pt/pt.dcm": ["RadiopharmaceuticalInformationSequence", "Units", "DecayCorrection"],
    "ecg/ecg.dcm": ["WaveformSequence"],
    "sr/report.dcm": ["ConceptNameCodeSequence", "CurrentRequestedProcedureEvidenceSequence"],
    "pr/gsps.dcm": ["ReferencedSeriesSequence", "GraphicAnnotationSequence"],
    "us/us_multi.dcm": ["FrameIncrementPointer", "FrameTime", "NumberOfFrames"],
    "doc/letter.dcm": ["MIMETypeOfEncapsulatedDocument"],
    "vr/every_vr.dcm": ["FrameIncrementPointer"],
}
for rel, kws in keep.items():
    for kw in kws:
        if kw not in outs[rel]: bad(f"{rel}: lost {kw}")
for rel in ("sr/report.dcm", "ko/ko.dcm"):
    if "ContentSequence" in outs[rel] and not CONTENT_KEPT: bad(f"{rel}: ContentSequence kept against the profile")
if outs["rt/rtstruct.dcm"].ROIContourSequence[0].ContourSequence[0].ContourData != [0, 0, 0, 1, 0, 0, 0, 1, 0]: bad("contour data changed")
seg = outs["seg/seg.dcm"]
srcs = [f.DerivationImageSequence[0].SourceImageSequence[0].ReferencedSOPInstanceUID for f in seg.PerFrameFunctionalGroupsSequence]
if srcs != [ct[0].SOPInstanceUID, ct[1].SOPInstanceUID]: bad(f"seg sources wrong {srcs}")
for rel, ds in outs.items():
    src_ds = pydicom.dcmread(inroot + rel)
    for kw in ["Modality", "SOPClassUID", "Rows", "Columns", "BitsAllocated", "NumberOfFrames", "PhotometricInterpretation", "ImageType"]:
        if kw in src_ds and src_ds.get(kw) != ds.get(kw): bad(f"{rel}: {kw} changed")

burned = run.get("burnedInRisk")
print("burned-in risk reported:", burned, "expected:", len(BURNED))
if burned != len(BURNED): bad("burned-in count differs")
print("PROBLEMS:", len(problems))
for p in problems: print(" -", p)
sys.exit(1 if problems else 0)
