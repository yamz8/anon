# Writes a wide matrix of made-up DICOM files for bin/e2e.
# No real patient data. Every identifying value carries a marker so leftovers
# can be found by scanning output bytes: "ZZQ" in text, years 1937/1938 in
# dates, and the UID root 1.2.826.0.1.3680043.9.7777.
import sys, os, json, struct
import gdcm
import numpy as np
from pydicom import dcmread
from pydicom.dataset import Dataset, FileMetaDataset
from pydicom.sequence import Sequence
from pydicom.tag import Tag
from pydicom import uid as U
from pydicom.encaps import encapsulate

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
R = "1.2.826.0.1.3680043.9.7777"
n = [0]
def newuid(kind):
    n[0] += 1
    return f"{R}.{kind}.{n[0]}"

expect = {}  # relative path -> expectation ("ok", "burned", "error")

# Shared patient/study identity: two patients, so date shifts can be compared.
PATIENTS = {
    "A": dict(name="ZZQALPHA^ANNA^M", pid="ZZQ-A-1001", birth="19370412", study=newuid(1), frame=newuid(9)),
    "B": dict(name="ZZQBETA^BO", pid="ZZQ-B-2002", birth="19380911", study=newuid(1), frame=newuid(9)),
}

def item(**kw):
    d = Dataset()
    for k, v in kw.items():
        setattr(d, k, v)
    return d

def code(value, scheme, meaning):
    return item(CodeValue=value, CodingSchemeDesignator=scheme, CodeMeaning=meaning)

def base(sop_class, modality, patient="A", series=None, date="19370501", charset="ISO_IR 100"):
    p = PATIENTS[patient]
    ds = Dataset()
    ds.SpecificCharacterSet = charset
    ds.SOPClassUID = sop_class
    ds.SOPInstanceUID = newuid(3)
    ds.InstanceCreationDate = date; ds.InstanceCreationTime = "101500"
    ds.InstanceCreatorUID = R + ".99"
    ds.StudyDate = date; ds.SeriesDate = date; ds.AcquisitionDate = date; ds.ContentDate = date
    ds.StudyTime = "101500.123456"; ds.SeriesTime = "101501"; ds.AcquisitionTime = "101502"; ds.ContentTime = "101503"
    ds.AcquisitionDateTime = date + "101502.000000+0100"
    ds.AccessionNumber = "ZZQACC998877"
    ds.Modality = modality
    ds.Manufacturer = "SYNTHETICO"
    ds.InstitutionName = "ZZQ General Hospital"
    ds.InstitutionAddress = "ZZQ 1 Example Street"
    ds.InstitutionalDepartmentName = "ZZQ Radiology"
    ds.StationName = "ZZQSTATION1"
    ds.ReferringPhysicianName = "ZZQDOC^REFERRER"
    ds.ReferringPhysicianTelephoneNumbers = "ZZQ555 0100"
    ds.PerformingPhysicianName = ["ZZQDOC^PERF", "ZZQDOC^PERF2"]
    ds.OperatorsName = "ZZQTECH^OP"
    ds.NameOfPhysiciansReadingStudy = "ZZQDOC^READER"
    ds.PhysiciansOfRecord = "ZZQDOC^RECORD"
    ds.StudyDescription = "ZZQ study description"
    ds.SeriesDescription = "ZZQ series description"
    ds.RequestingPhysician = "ZZQDOC^REQ"
    ds.PatientName = p["name"]
    ds.PatientID = p["pid"]
    ds.IssuerOfPatientID = "ZZQISSUER"
    ds.PatientBirthDate = p["birth"]
    ds.PatientBirthTime = "033000"
    ds.PatientSex = "F"
    ds.PatientAge = "087Y"
    ds.PatientSize = "1.71"; ds.PatientWeight = "64"
    ds.PatientAddress = "ZZQ 2 Patient Road"
    ds.PatientTelephoneNumbers = "ZZQ555 0199"
    ds.PatientMotherBirthName = "ZZQMOTHER^MAIDEN"
    ds.MilitaryRank = "ZZQRANK"
    ds.EthnicGroup = "ZZQETHNIC"
    ds.Occupation = "ZZQOCCUPATION"
    ds.AdditionalPatientHistory = "ZZQ history of things"
    ds.PatientComments = "ZZQ comments"
    ds.OtherPatientNames = ["ZZQOTHER^ONE", "ZZQOTHER^TWO"]
    ds.OtherPatientIDsSequence = Sequence([item(PatientID="ZZQ-MRN-555", TypeOfPatientID="TEXT", IssuerOfPatientID="ZZQISS")])
    ds.StudyInstanceUID = p["study"]
    ds.SeriesInstanceUID = series or newuid(2)
    ds.FrameOfReferenceUID = p["frame"]
    ds.StudyID = "ZZQSTUDYID"
    ds.SeriesNumber = 1; ds.InstanceNumber = 1
    ds.DeviceSerialNumber = "ZZQSERIAL"
    ds.ProtocolName = "ZZQ protocol"
    ds.RequestAttributesSequence = Sequence([item(
        RequestedProcedureID="ZZQRP1", ScheduledProcedureStepID="ZZQSPS1",
        ScheduledProcedureStepDescription="ZZQ step",
        ReferencedStudySequence=Sequence([item(ReferencedSOPClassUID="1.2.840.10008.3.1.2.3.1", ReferencedSOPInstanceUID=newuid(8))]),
    )])
    ds.PerformedProcedureStepStartDate = date
    ds.PerformedProcedureStepID = "ZZQPPS"
    ds.PerformedProcedureStepDescription = "ZZQ performed"
    # Private group with a creator, a nested private sequence, and a private PN.
    block = ds.private_block(0x0009, "ZZQ VENDOR", create=True)
    block.add_new(0x01, "LO", "ZZQ operator note")
    block.add_new(0x02, "SQ", Sequence([item(PatientName="ZZQINSIDE^PRIVATE")]))
    block.add_new(0x03, "PN", "ZZQPRIVATE^PN")
    return ds

def image(ds, rows=8, cols=8, frames=1, bits=16, samples=1, photometric="MONOCHROME2"):
    ds.Rows = rows; ds.Columns = cols; ds.SamplesPerPixel = samples
    ds.PhotometricInterpretation = photometric
    ds.BitsAllocated = bits; ds.BitsStored = bits if bits == 8 else 12; ds.HighBit = ds.BitsStored - 1
    ds.PixelRepresentation = 0
    if samples > 1:
        ds.PlanarConfiguration = 0
    if frames > 1:
        ds.NumberOfFrames = frames
    dtype = np.uint8 if bits == 8 else np.uint16
    count = rows * cols * frames * samples
    ds.PixelData = (np.arange(count) % (255 if bits == 8 else 4095)).astype(dtype).tobytes()
    return ds

def save(rel, ds, ts=U.ExplicitVRLittleEndian, want="ok", meta_extra=None, raw_pixels=None):
    path = os.path.join(out, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    meta = FileMetaDataset()
    meta.MediaStorageSOPClassUID = ds.SOPClassUID
    meta.MediaStorageSOPInstanceUID = ds.SOPInstanceUID
    meta.TransferSyntaxUID = ts
    meta.ImplementationClassUID = R + ".1"
    meta.ImplementationVersionName = "ZZQIMPL"
    meta.SourceApplicationEntityTitle = "ZZQSCANNER"
    if meta_extra:
        meta_extra(meta)
    ds.file_meta = meta
    ds.preamble = b"\0" * 128
    if raw_pixels is not None:
        ds.PixelData = raw_pixels
        ds["PixelData"].VR = "OB"
        ds["PixelData"].is_undefined_length = True
    ds.save_as(path, enforce_file_format=True)
    expect[rel] = want
    return ds

# --- Modalities, explicit VR little endian unless noted -------------------
ct_series = newuid(2)
cts = []
for i in range(3):
    ds = image(base(U.CTImageStorage, "CT", series=ct_series))
    ds.InstanceNumber = i + 1
    ds.ImageType = ["ORIGINAL", "PRIMARY", "AXIAL"]
    if cts:
        ds.ReferencedImageSequence = Sequence([item(ReferencedSOPClassUID=U.CTImageStorage, ReferencedSOPInstanceUID=cts[0].SOPInstanceUID)])
    ts = U.ImplicitVRLittleEndian if i == 2 else U.ExplicitVRLittleEndian
    cts.append(save(f"ct/slice{i+1}.dcm", ds, ts))

mr = image(base(U.MRImageStorage, "MR"))
mr.ScanningSequence = "SE"; mr.SequenceVariant = "NONE"
save("mr/IMG0001", mr, U.ImplicitVRLittleEndian)  # no extension

cr = image(base(U.ComputedRadiographyImageStorage, "CR"))
cr.ViewCodeSequence = Sequence([code("R-10206", "SRT", "frontal")])
save("cr/CR.DCM", cr)  # upper-case extension

dx = image(base(U.DigitalXRayImageStorageForPresentation, "DX", patient="B", date="19380602"))
dx.BurnedInAnnotation = "NO"
dx.DetectorID = "ZZQDETECTOR"
save("dx/dx.dcm", dx)

mg = image(base(U.DigitalMammographyXRayImageStorageForPresentation, "MG", patient="B", date="19380603"))
mg.BurnedInAnnotation = "YES"  # explicit burned-in flag
save("mg/mg.dcm", mg, want="burned")

us = image(base(U.UltrasoundImageStorage, "US"), samples=3, bits=8, photometric="RGB")
save("us/us_single.dcm", us, want="burned")

usm = image(base(U.UltrasoundMultiFrameImageStorage, "US"), frames=5, samples=3, bits=8, photometric="RGB")
usm.FrameTime = "33.3"; usm.FrameIncrementPointer = Tag(0x0018, 0x1063)  # AT
save("us/us_multi.dcm", usm, want="burned")

sc = image(base(U.SecondaryCaptureImageStorage, "OT"), bits=8)
save("sc/sc.dcm", sc, want="burned")

xa = image(base(U.XRayAngiographicImageStorage, "XA"), frames=4)
xa.BurnedInAnnotation = "NO"
xa.FrameIncrementPointer = Tag(0x0018, 0x1063); xa.FrameTime = "40"
save("xa/xa.dcm", xa)

pt = image(base(U.PositronEmissionTomographyImageStorage, "PT"))
pt.RadiopharmaceuticalInformationSequence = Sequence([item(
    Radiopharmaceutical="FDG", RadiopharmaceuticalStartTime="090000",
    RadiopharmaceuticalStartDateTime="19370501090000",
    RadionuclideTotalDose="370000000",
    RadionuclideCodeSequence=Sequence([code("C-111A1", "SRT", "^18^Fluorine")]))])
pt.Units = "BQML"; pt.DecayCorrection = "START"; pt.CorrectedImage = ["ATTN", "DECY"]
save("pt/pt.dcm", pt)

nm = image(base(U.NuclearMedicineImageStorage, "NM"), frames=2)
nm.FrameIncrementPointer = Tag(0x0054, 0x0080)
nm.SliceVector = [1, 2]; nm.NumberOfSlices = 2
save("nm/nm.dcm", nm)

vl = image(base(U.VLPhotographicImageStorage, "XC"), bits=8, samples=3, photometric="RGB")
save("vl/photo.dcm", vl, want="burned")

# Structured report: nested content four levels deep with names, dates and free text.
sr = base(U.ComprehensiveSRStorage, "SR")
sr.ValueType = "CONTAINER"; sr.ContinuityOfContent = "SEPARATE"
sr.CompletionFlag = "COMPLETE"; sr.VerificationFlag = "VERIFIED"
sr.ConceptNameCodeSequence = Sequence([code("18748-4", "LN", "Diagnostic Imaging Report")])
sr.VerifyingObserverSequence = Sequence([item(VerifyingObserverName="ZZQDOC^VERIFIER", VerificationDateTime="19370502120000",
    VerifyingOrganization="ZZQ Org")])
sr.AuthorObserverSequence = Sequence([item(ObserverType="PSN", PersonName="ZZQDOC^AUTHOR",
    InstitutionName="ZZQ Author Hospital")])
deep = item(RelationshipType="CONTAINS", ValueType="PNAME", PersonName="ZZQDEEP^PERSON",
            ConceptNameCodeSequence=Sequence([code("121008", "DCM", "Person Observer Name")]))
level3 = item(RelationshipType="CONTAINS", ValueType="CONTAINER", ContinuityOfContent="SEPARATE",
              ConceptNameCodeSequence=Sequence([code("111", "99Z", "c3")]), ContentSequence=Sequence([deep,
              item(RelationshipType="CONTAINS", ValueType="DATE", Date="19370503", ConceptNameCodeSequence=Sequence([code("1", "99Z", "d")])),
              item(RelationshipType="CONTAINS", ValueType="DATETIME", DateTime="19370503101010", ConceptNameCodeSequence=Sequence([code("2", "99Z", "dt")])),
              item(RelationshipType="CONTAINS", ValueType="TIME", Time="101010", ConceptNameCodeSequence=Sequence([code("3", "99Z", "t")])),
              item(RelationshipType="CONTAINS", ValueType="UIDREF", UID=cts[0].StudyInstanceUID, ConceptNameCodeSequence=Sequence([code("4", "99Z", "u")]))]))
level2 = item(RelationshipType="CONTAINS", ValueType="CONTAINER", ContinuityOfContent="SEPARATE",
              ConceptNameCodeSequence=Sequence([code("222", "99Z", "c2")]), ContentSequence=Sequence([level3,
              item(RelationshipType="CONTAINS", ValueType="TEXT", TextValue="ZZQ free text naming the patient",
                   ConceptNameCodeSequence=Sequence([code("121071", "DCM", "Finding")])),
              item(RelationshipType="CONTAINS", ValueType="IMAGE", ConceptNameCodeSequence=Sequence([code("5", "99Z", "img")]),
                   ReferencedSOPSequence=Sequence([item(ReferencedSOPClassUID=U.CTImageStorage, ReferencedSOPInstanceUID=cts[1].SOPInstanceUID)]))]))
sr.ContentSequence = Sequence([level2])
sr.CurrentRequestedProcedureEvidenceSequence = Sequence([item(StudyInstanceUID=cts[0].StudyInstanceUID,
    ReferencedSeriesSequence=Sequence([item(SeriesInstanceUID=ct_series, ReferencedSOPSequence=Sequence(
        [item(ReferencedSOPClassUID=U.CTImageStorage, ReferencedSOPInstanceUID=c.SOPInstanceUID) for c in cts]))]))])
srds = save("sr/report.dcm", sr)

# RT structure set referencing the CT series, and plan/dose referencing it.
rts = base(U.RTStructureSetStorage, "RTSTRUCT")
rts.StructureSetLabel = "ZZQ label"; rts.StructureSetName = "ZZQ name"
rts.StructureSetDate = "19370504"; rts.StructureSetTime = "120000"
rts.ReferencedFrameOfReferenceSequence = Sequence([item(FrameOfReferenceUID=PATIENTS["A"]["frame"],
    RTReferencedStudySequence=Sequence([item(ReferencedSOPClassUID="1.2.840.10008.3.1.2.3.1", ReferencedSOPInstanceUID=cts[0].StudyInstanceUID,
        RTReferencedSeriesSequence=Sequence([item(SeriesInstanceUID=ct_series,
            ContourImageSequence=Sequence([item(ReferencedSOPClassUID=U.CTImageStorage, ReferencedSOPInstanceUID=c.SOPInstanceUID) for c in cts]))]))]))])
rts.StructureSetROISequence = Sequence([item(ROINumber=1, ReferencedFrameOfReferenceUID=PATIENTS["A"]["frame"], ROIName="ZZQ tumour", ROIGenerationAlgorithm="MANUAL")])
rts.ROIContourSequence = Sequence([item(ReferencedROINumber=1, ContourSequence=Sequence([item(ContourGeometricType="CLOSED_PLANAR",
    NumberOfContourPoints=3, ContourData=[0, 0, 0, 1, 0, 0, 0, 1, 0],
    ContourImageSequence=Sequence([item(ReferencedSOPClassUID=U.CTImageStorage, ReferencedSOPInstanceUID=cts[0].SOPInstanceUID)]))]))])
rts.RTROIObservationsSequence = Sequence([item(ObservationNumber=1, ReferencedROINumber=1, RTROIInterpretedType="PTV", ROIInterpreter="ZZQDOC^INTERP")])
save("rt/rtstruct.dcm", rts)

plan = base(U.RTPlanStorage, "RTPLAN")
plan.RTPlanLabel = "ZZQ plan"; plan.RTPlanName = "ZZQ plan name"; plan.RTPlanDate = "19370505"; plan.RTPlanTime = "1200"
plan.ReviewerName = "ZZQDOC^REVIEW"; plan.ReviewDate = "19370506"; plan.ReviewTime = "1300"; plan.ApprovalStatus = "APPROVED"
plan.ReferencedStructureSetSequence = Sequence([item(ReferencedSOPClassUID=U.RTStructureSetStorage, ReferencedSOPInstanceUID=rts.SOPInstanceUID)])
plan.PlanIntent = "CURATIVE"; plan.RTPlanGeometry = "PATIENT"
planDs = save("rt/rtplan.dcm", plan)

dose = base(U.RTDoseStorage, "RTDOSE")
dose.Rows = 2; dose.Columns = 2; dose.NumberOfFrames = 2; dose.SamplesPerPixel = 1; dose.PhotometricInterpretation = "MONOCHROME2"
dose.BitsAllocated = 32; dose.BitsStored = 32; dose.HighBit = 31; dose.PixelRepresentation = 0
dose.DoseUnits = "GY"; dose.DoseType = "PHYSICAL"; dose.DoseSummationType = "PLAN"; dose.DoseGridScaling = "0.0001"
dose.GridFrameOffsetVector = [0, 1]; dose.FrameIncrementPointer = Tag(0x3004, 0x000C)
dose.ReferencedRTPlanSequence = Sequence([item(ReferencedSOPClassUID=U.RTPlanStorage, ReferencedSOPInstanceUID=plan.SOPInstanceUID)])
dose.PixelData = np.arange(8, dtype=np.uint32).tobytes()
save("rt/rtdose.dcm", dose)

# Segmentation: functional groups whose source references must remap too.
seg = image(base(U.SegmentationStorage, "SEG"), frames=2, bits=8)
seg.BitsAllocated = 1; seg.BitsStored = 1; seg.HighBit = 0
seg.PixelData = bytes(16)
seg.SegmentationType = "BINARY"; seg.ContentLabel = "ZZQLABEL"; seg.ContentCreatorName = "ZZQDOC^SEGMENTER"
seg.SegmentSequence = Sequence([item(SegmentNumber=1, SegmentLabel="ZZQ lesion", SegmentAlgorithmType="MANUAL",
    SegmentedPropertyCategoryCodeSequence=Sequence([code("T-D0050", "SRT", "Tissue")]))])
seg.ReferencedSeriesSequence = Sequence([item(SeriesInstanceUID=ct_series,
    ReferencedInstanceSequence=Sequence([item(ReferencedSOPClassUID=U.CTImageStorage, ReferencedSOPInstanceUID=c.SOPInstanceUID) for c in cts]))])
seg.PerFrameFunctionalGroupsSequence = Sequence([item(
    DerivationImageSequence=Sequence([item(SourceImageSequence=Sequence([item(ReferencedSOPClassUID=U.CTImageStorage, ReferencedSOPInstanceUID=cts[f].SOPInstanceUID)]))]),
    FrameContentSequence=Sequence([item(FrameAcquisitionDateTime="19370501101502", FrameReferenceDateTime="19370501101502")]),
    SegmentIdentificationSequence=Sequence([item(ReferencedSegmentNumber=1)])) for f in range(2)])
seg.SharedFunctionalGroupsSequence = Sequence([item(PixelMeasuresSequence=Sequence([item(PixelSpacing=[1, 1], SliceThickness="1")]))])
seg.DimensionOrganizationSequence = Sequence([item(DimensionOrganizationUID=newuid(7))])
save("seg/seg.dcm", seg)

ko = base(U.KeyObjectSelectionDocumentStorage, "KO")
ko.ValueType = "CONTAINER"; ko.ContinuityOfContent = "SEPARATE"
ko.ConceptNameCodeSequence = Sequence([code("113000", "DCM", "Of Interest")])
ko.ContentSequence = Sequence([item(RelationshipType="CONTAINS", ValueType="IMAGE",
    ReferencedSOPSequence=Sequence([item(ReferencedSOPClassUID=U.CTImageStorage, ReferencedSOPInstanceUID=cts[2].SOPInstanceUID)]))])
ko.CurrentRequestedProcedureEvidenceSequence = sr.CurrentRequestedProcedureEvidenceSequence
save("ko/ko.dcm", ko)

pr = base(U.GrayscaleSoftcopyPresentationStateStorage, "PR")
pr.ContentLabel = "ZZQPRLABEL"; pr.ContentDescription = "ZZQ pr description"; pr.ContentCreatorName = "ZZQDOC^PR"
pr.PresentationCreationDate = "19370507"; pr.PresentationCreationTime = "1000"
pr.ReferencedSeriesSequence = Sequence([item(SeriesInstanceUID=ct_series,
    ReferencedImageSequence=Sequence([item(ReferencedSOPClassUID=U.CTImageStorage, ReferencedSOPInstanceUID=cts[0].SOPInstanceUID)]))])
pr.GraphicAnnotationSequence = Sequence([item(GraphicLayer="L1", TextObjectSequence=Sequence([item(
    UnformattedTextValue="ZZQ annotation with a name", AnchorPointAnnotationUnits="PIXEL", AnchorPoint=[1, 1], AnchorPointVisibility="N")]))])
save("pr/gsps.dcm", pr)

pdf = base(U.EncapsulatedPDFStorage, "DOC")
pdf.DocumentTitle = "ZZQ discharge letter"; pdf.MIMETypeOfEncapsulatedDocument = "application/pdf"
pdf.BurnedInAnnotation = "YES"
pdf.EncapsulatedDocument = b"%PDF-1.4\n% made-up document, not a real letter\n%%EOF\n"
save("doc/letter.dcm", pdf, want="burned")

ecg = base(U.TwelveLeadECGWaveformStorage, "ECG")
ecg.WaveformSequence = Sequence([item(WaveformOriginality="ORIGINAL", NumberOfWaveformChannels=1, NumberOfWaveformSamples=4,
    SamplingFrequency="500", WaveformBitsAllocated=16, WaveformSampleInterpretation="SS",
    ChannelDefinitionSequence=Sequence([item(ChannelSourceSequence=Sequence([code("5.6.3-9-1", "SCPECG", "Lead I")]), ChannelSensitivity="1",
        ChannelSensitivityUnitsSequence=Sequence([code("uV", "UCUM", "microvolt")]), WaveformBitsStored=16)]),
    WaveformData=np.array([1, -1, 2, -2], dtype=np.int16).tobytes())])
ecg.WaveformAnnotationSequence = Sequence([item(UnformattedTextValue="ZZQ ECG note")])
save("ecg/ecg.dcm", ecg)

# --- Every VR, unlisted tags, overlays, curves, undefined lengths --------
v = image(base(U.CTImageStorage, "CT", patient="B", date="19380601"))
v.add_new(0x00080119, "UC", "ZZQ long code value")            # LongCodeValue UC
v.add_new(0x00080120, "UR", "http://zzq.example/patient")     # URNCodeValue UR
v.add_new(0x00189074, "DT", "19380601101010")                  # unlisted DT
v.add_new(0x0040A075, "PN", "ZZQUNLISTED^OBSERVER")            # VerifyingObserverName at top level
v.add_new(0x00181800, "CS", "N")                                # AcquisitionTimeSynchronized
v.add_new(0x00280009, "AT", [Tag(0x0018, 0x1063)])
v.add_new(0x00189219, "FD", 1.5)                                # FD
v.add_new(0x00189087, "FD", 2.5)
v.add_new(0x0018601C, "UL", 7)                                  # UL
v.add_new(0x00186020, "SL", -7)                                 # SL
v.add_new(0x00280106, "US", 0)                                  # US
v.add_new(0x00720082, "SV", [-5])                               # SV
v.add_new(0x00720083, "UV", [5])                                # UV
v.add_new(0x00660040, "OL", struct.pack("<2I", 1, 2))           # OL
v.add_new(0x00640009, "OF", np.array([0.5, 1.5], dtype=np.float32).tobytes())
v.add_new(0x00660023, "OF", np.array([0.5], dtype=np.float32).tobytes())
v.add_new(0x00189090, "FD", [1.0, 2.0, 3.0])
v.add_new(0x00102160, "SH", "ZZQETH")                            # EthnicGroup dup ok
v.add_new(0x00321060, "LO", "ZZQ requested procedure")
v.add_new(0x00324000, "LT", "ZZQ study comments\nline two")
v.add_new(0x40084000, "ST", "ZZQ results comments")
v.add_new(0x00400275, "SQ", Sequence([item(ScheduledProcedureStepStartDate="19380601", ScheduledPerformingPhysicianName="ZZQDOC^SCHED")]))
v.add_new(0x00101000, "LO", "ZZQ-OTHERID")
# Overlay with comments and data, and retired curve group.
v.add_new(0x60000010, "US", 8); v.add_new(0x60000011, "US", 8)
v.add_new(0x60000040, "CS", "G"); v.add_new(0x60000050, "SS", [1, 1])
v.add_new(0x60000100, "US", 1); v.add_new(0x60000102, "US", 0)
v.add_new(0x60004000, "LT", "ZZQ overlay comment")
v.add_new(0x60003000, "OW", bytes(8))
v.add_new(0x50000005, "US", 2); v.add_new(0x50000010, "US", 1)
v.add_new(0x50002500, "LO", "ZZQ curve label")
v.add_new(0x50003000, "OW", bytes(4))
# Undefined-length sequence with an undefined-length item and an empty sequence.
v.add_new(0x00081110, "SQ", Sequence([item(ReferencedSOPClassUID="1.2.840.10008.3.1.2.3.1", ReferencedSOPInstanceUID=PATIENTS["B"]["study"])]))
v["ReferencedStudySequence"].is_undefined_length = True
v.add_new(0x00081111, "SQ", Sequence([]))  # empty ReferencedPerformedProcedureStepSequence
v.add_new(0x00082112, "SQ", Sequence([item()]))  # SourceImageSequence with an empty item
v.PatientName = "ZZQ漢字^名=ZZQ^Name"  # needs UTF-8
v.SpecificCharacterSet = "ISO_IR 192"
v.ImageComments = "ZZQ ümlaut and 漢字 comments"
# A second private creator in the same group, and an odd-group block without creator.
b2 = v.private_block(0x0009, "ZZQ OTHER", create=True); b2.add_new(0x10, "UT", "ZZQ private UT")
v.add_new(0x00110010, "LO", "ZZQ CREATOR"); v.add_new(0x00111001, "UN", b"ZZQ raw UN bytes")
v.add_new(0x00191010, "UN", b"ZZQ orphan private without creator")
save("vr/every_vr.dcm", v)
# Same but implicit VR so private/unknown tags have no VR on disk.
v.SOPInstanceUID = newuid(3)
save("vr/every_vr_implicit.dcm", v, U.ImplicitVRLittleEndian)

# Group length elements in the dataset (retired, but scanners still write them).
gl = image(base(U.CTImageStorage, "CT", patient="B", date="19380601"))
gl.SOPInstanceUID = newuid(3)
save("odd/group_lengths.dcm", gl)
# pydicom drops group lengths on write, so insert them into the bytes.
path = os.path.join(out, "odd/group_lengths.dcm")
data = open(path, "rb").read()
pos = 132
def element(pos):
    group, elem = struct.unpack_from("<HH", data, pos); vr = data[pos+4:pos+6]
    if vr in (b"OB", b"OW", b"OF", b"SQ", b"UT", b"UN", b"OL", b"OD", b"OV", b"UC", b"UR", b"SV", b"UV"):
        length = struct.unpack_from("<I", data, pos+8)[0]; head = 12
    else:
        length = struct.unpack_from("<H", data, pos+6)[0]; head = 8
    assert length != 0xFFFFFFFF
    return group, pos + head + length
groups = []
while pos < len(data):
    group, end = element(pos)
    if groups and groups[-1][0] == group: groups[-1][2] = end
    else: groups.append([group, pos, end])
    pos = end
outb = bytearray(data[:132])
for group, start, end in groups:
    if group % 2 == 0:
        if group == 2:
            outb += data[start:end]; continue
        outb += struct.pack("<HH2sHI", group, 0, b"UL", 4, end - start)
    outb += data[start:end]
open(path, "wb").write(outb)

# Meta with group length and private information.
mp = image(base(U.CTImageStorage, "CT", patient="B", date="19380601"))
def extra(meta):
    meta.PrivateInformationCreatorUID = R + ".55"
    meta.PrivateInformation = b"ZZQ private meta info"
    meta.SendingApplicationEntityTitle = "ZZQSENDER"
save("odd/meta_private.dcm", mp, meta_extra=extra)

# Trailing padding and an odd-length-ish value pydicom pads.
tp = image(base(U.CTImageStorage, "CT", patient="B", date="19380601"))
tp.add_new(0xFFFCFFFC, "OB", b"\0" * 64)
save("odd/trailing_padding.dcm", tp)

# Two copies of one instance (same SOP Instance UID, different files).
dup = image(base(U.CTImageStorage, "CT", patient="B", date="19380601"))
save("dup/a.dcm", dup)
save("dup/b.dcm", dup)

# Unicode and spaces in the path.
uni = image(base(U.CTImageStorage, "CT", patient="B", date="19380601"))
save("üñí cödé/ZZQ name in filename.dcm", uni)

# Big multi-frame file: 120 frames of 512x512 16-bit (60 MB).
big = base(U.EnhancedCTImageStorage if hasattr(U, "EnhancedCTImageStorage") else U.CTImageStorage, "CT", patient="B", date="19380601")
big.Rows = 512; big.Columns = 512; big.NumberOfFrames = 120; big.SamplesPerPixel = 1
big.PhotometricInterpretation = "MONOCHROME2"; big.BitsAllocated = 16; big.BitsStored = 12; big.HighBit = 11; big.PixelRepresentation = 0
big.PixelData = (np.arange(512 * 512 * 120, dtype=np.uint32) % 4096).astype(np.uint16).tobytes()
save("big/enhanced_ct.dcm", big)

# --- Transfer syntaxes anon must refuse, never skip ----------------------
for name, ts in [("jpeg_baseline", U.JPEGBaseline8Bit), ("jpeg_lossless", U.JPEGLosslessSV1),
                 ("j2k", U.JPEG2000Lossless), ("rle", U.RLELossless), ("jpegls", U.JPEGLSLossless)]:
    d = image(base(U.CTImageStorage, "CT", patient="B", date="19380601"))
    # Fixtures are not decodable images, so the readers are not asked to accept
    # them here. anon still anonymizes the tags and copies the fragments.
    save(f"compressed/{name}.dcm", d, ts, want="error", raw_pixels=encapsulate([b"\xff\xd8 fake frame \xff\xd9"]))
bed = image(base(U.CTImageStorage, "CT", patient="B", date="19380601"))
bed.file_meta = FileMetaDataset()
save("compressed/deflated.dcm", bed, U.DeflatedExplicitVRLittleEndian, want="error")
be = image(base(U.CTImageStorage, "CT", patient="B", date="19380601"))
save("compressed/big_endian.dcm", be, U.ExplicitVRBigEndian, want="error")

# --- Broken and non-DICOM files ------------------------------------------
os.makedirs(os.path.join(out, "broken"), exist_ok=True)
good = open(os.path.join(out, "ct/slice1.dcm"), "rb").read()
open(os.path.join(out, "broken/empty.dcm"), "wb").close(); expect["broken/empty.dcm"] = "error"
open(os.path.join(out, "broken/truncated.dcm"), "wb").write(good[: len(good) // 2]); expect["broken/truncated.dcm"] = "error"
open(os.path.join(out, "broken/notes.txt"), "w").write("ZZQ not dicom\n"); expect["broken/notes.txt"] = "skip"
nopre = good[132:]  # dataset without preamble and DICM: old ACR-NEMA style
open(os.path.join(out, "broken/no_preamble.dcm"), "wb").write(nopre); expect["broken/no_preamble.dcm"] = "error"
bad_len = bytearray(good); i = bad_len.find(b"ZZQALPHA"); bad_len[i-2:i] = struct.pack("<H", 60000)
open(os.path.join(out, "broken/bad_length.dcm"), "wb").write(bad_len); expect["broken/bad_length.dcm"] = "error"
os.symlink("../ct/slice1.dcm", os.path.join(out, "broken/link_to_slice1.dcm")); expect["broken/link_to_slice1.dcm"] = "link"

# DICOMDIR: its directory records hold names and point at original file names.
dd = Dataset()
dd.SpecificCharacterSet = "ISO_IR 100"
dd.FileSetID = "ZZQSET"
dd.OffsetOfTheFirstDirectoryRecordOfTheRootDirectoryEntity = 0
dd.OffsetOfTheLastDirectoryRecordOfTheRootDirectoryEntity = 0
dd.FileSetConsistencyFlag = 0
dd.DirectoryRecordSequence = Sequence([item(OffsetOfTheNextDirectoryRecord=0, RecordInUseFlag=0xFFFF,
    OffsetOfReferencedLowerLevelDirectoryEntity=0, DirectoryRecordType="PATIENT",
    PatientName="ZZQDIR^PATIENT", PatientID="ZZQ-DIR-1")])
dd.SOPClassUID = "1.2.840.10008.1.3.10"; dd.SOPInstanceUID = newuid(3)
save("DICOMDIR", dd, want="dicomdir")

# Both readers must accept every input meant to be read, or the check proves nothing.
for rel, want in expect.items():
    if want in ("ok", "burned"):
        path = os.path.join(out, rel)
        dcmread(path).decode()
        reader = gdcm.Reader(); reader.SetFileName(path)
        assert reader.Read(), path
print(len(expect), "files written")
