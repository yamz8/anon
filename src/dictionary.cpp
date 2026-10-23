#include "dictionary.h"

#include <QCoreApplication>
#include <QHash>

namespace dicom::dictionary {
namespace {

// Actions follow PS3.15 2024 Table E.1-1, folded as described in the header.
// A 0 action means the tag is listed only for its value representation.
const Entry entries[] = {
    // File meta information.
    {0x00020000, "UL", "FileMetaInformationGroupLength", 0},
    {0x00020001, "OB", "FileMetaInformationVersion", 0},
    {0x00020002, "UI", "MediaStorageSOPClassUID", 0},
    {0x00020003, "UI", "MediaStorageSOPInstanceUID", 'U'},
    {0x00020010, "UI", "TransferSyntaxUID", 0},
    {0x00020012, "UI", "ImplementationClassUID", 0},
    {0x00020013, "SH", "ImplementationVersionName", 0},
    {0x00020016, "AE", "SourceApplicationEntityTitle", 'X'},
    {0x00020100, "UI", "PrivateInformationCreatorUID", 'X'},
    {0x00020102, "OB", "PrivateInformation", 'X'},

    {0x00080005, "CS", "SpecificCharacterSet", 0},
    {0x00080008, "CS", "ImageType", 0},
    {0x00080012, "DA", "InstanceCreationDate", 'X'},
    {0x00080013, "TM", "InstanceCreationTime", 'X'},
    {0x00080014, "UI", "InstanceCreatorUID", 'U'},
    {0x00080015, "DT", "InstanceCoercionDateTime", 'X'},
    {0x00080016, "UI", "SOPClassUID", 0},
    {0x00080018, "UI", "SOPInstanceUID", 'U'},
    {0x00080020, "DA", "StudyDate", 'Z'},
    {0x00080021, "DA", "SeriesDate", 'X'},
    {0x00080022, "DA", "AcquisitionDate", 'Z'},
    {0x00080023, "DA", "ContentDate", 'Z'},
    {0x00080024, "DA", "OverlayDate", 'X'},
    {0x00080025, "DA", "CurveDate", 'X'},
    {0x0008002A, "DT", "AcquisitionDateTime", 'X'},
    {0x00080030, "TM", "StudyTime", 'Z'},
    {0x00080031, "TM", "SeriesTime", 'X'},
    {0x00080032, "TM", "AcquisitionTime", 'Z'},
    {0x00080033, "TM", "ContentTime", 'Z'},
    {0x00080034, "TM", "OverlayTime", 'X'},
    {0x00080035, "TM", "CurveTime", 'X'},
    {0x00080050, "SH", "AccessionNumber", 'Z'},
    {0x00080058, "UI", "FailedSOPInstanceUIDList", 'U'},
    {0x00080060, "CS", "Modality", 0},
    {0x00080064, "CS", "ConversionType", 0},
    {0x00080070, "LO", "Manufacturer", 0},
    {0x00080080, "LO", "InstitutionName", 'X'},
    {0x00080081, "ST", "InstitutionAddress", 'X'},
    {0x00080082, "SQ", "InstitutionCodeSequence", 'X'},
    {0x00080090, "PN", "ReferringPhysicianName", 'Z'},
    {0x00080092, "ST", "ReferringPhysicianAddress", 'X'},
    {0x00080094, "SH", "ReferringPhysicianTelephoneNumbers", 'X'},
    {0x00080096, "SQ", "ReferringPhysicianIdentificationSequence", 'X'},
    {0x0008009C, "PN", "ConsultingPhysicianName", 'Z'},
    {0x0008009D, "SQ", "ConsultingPhysicianIdentificationSequence", 'X'},
    {0x00080100, "SH", "CodeValue", 0},
    {0x00080102, "SH", "CodingSchemeDesignator", 0},
    {0x00080104, "LO", "CodeMeaning", 0},
    {0x00080201, "SH", "TimezoneOffsetFromUTC", 'X'},
    {0x00081010, "SH", "StationName", 'X'},
    {0x00081030, "LO", "StudyDescription", 'X'},
    {0x00081032, "SQ", "ProcedureCodeSequence", 'Z'},
    {0x0008103E, "LO", "SeriesDescription", 'X'},
    {0x00081040, "LO", "InstitutionalDepartmentName", 'X'},
    {0x00081041, "SQ", "InstitutionalDepartmentTypeCodeSequence", 'X'},
    {0x00081048, "PN", "PhysiciansOfRecord", 'X'},
    {0x00081049, "SQ", "PhysiciansOfRecordIdentificationSequence", 'X'},
    {0x00081050, "PN", "PerformingPhysicianName", 'X'},
    {0x00081052, "SQ", "PerformingPhysicianIdentificationSequence", 'X'},
    {0x00081060, "PN", "NameOfPhysiciansReadingStudy", 'X'},
    {0x00081062, "SQ", "PhysiciansReadingStudyIdentificationSequence", 'X'},
    {0x00081070, "PN", "OperatorsName", 'X'},
    {0x00081072, "SQ", "OperatorIdentificationSequence", 'X'},
    {0x00081080, "LO", "AdmittingDiagnosesDescription", 'X'},
    {0x00081084, "SQ", "AdmittingDiagnosesCodeSequence", 'X'},
    {0x00081090, "LO", "ManufacturerModelName", 0},
    {0x00081110, "SQ", "ReferencedStudySequence", 'Z'},
    {0x00081111, "SQ", "ReferencedPerformedProcedureStepSequence", 'Z'},
    {0x00081115, "SQ", "ReferencedSeriesSequence", 0},
    {0x00081120, "SQ", "ReferencedPatientSequence", 'X'},
    {0x00081140, "SQ", "ReferencedImageSequence", 0},
    {0x00081150, "UI", "ReferencedSOPClassUID", 0},
    {0x00081155, "UI", "ReferencedSOPInstanceUID", 'U'},
    {0x00081195, "UI", "TransactionUID", 'U'},
    {0x00081250, "SQ", "RelatedSeriesSequence", 0},
    {0x00082111, "ST", "DerivationDescription", 'X'},
    {0x00082112, "SQ", "SourceImageSequence", 0},
    {0x00083010, "UI", "IrradiationEventUID", 'U'},
    {0x00084000, "LT", "IdentifyingComments", 'X'},
    {0x00089215, "SQ", "DerivationCodeSequence", 0},

    {0x00100010, "PN", "PatientName", 'Z'},
    {0x00100020, "LO", "PatientID", 'Z'},
    {0x00100021, "LO", "IssuerOfPatientID", 'X'},
    {0x00100022, "CS", "TypeOfPatientID", 'X'},
    {0x00100024, "SQ", "IssuerOfPatientIDQualifiersSequence", 'X'},
    {0x00100030, "DA", "PatientBirthDate", 'Z'},
    {0x00100032, "TM", "PatientBirthTime", 'X'},
    {0x00100040, "CS", "PatientSex", 'Z'},
    {0x00100050, "SQ", "PatientInsurancePlanCodeSequence", 'X'},
    {0x00100101, "SQ", "PatientPrimaryLanguageCodeSequence", 'X'},
    {0x00100102, "SQ", "PatientPrimaryLanguageModifierCodeSequence", 'X'},
    {0x00101000, "LO", "OtherPatientIDs", 'X'},
    {0x00101001, "PN", "OtherPatientNames", 'X'},
    {0x00101002, "SQ", "OtherPatientIDsSequence", 'X'},
    {0x00101005, "PN", "PatientBirthName", 'X'},
    {0x00101010, "AS", "PatientAge", 'X'},
    {0x00101020, "DS", "PatientSize", 'X'},
    {0x00101030, "DS", "PatientWeight", 'X'},
    {0x00101040, "LO", "PatientAddress", 'X'},
    {0x00101050, "LO", "InsurancePlanIdentification", 'X'},
    {0x00101060, "PN", "PatientMotherBirthName", 'X'},
    {0x00101080, "LO", "MilitaryRank", 'X'},
    {0x00101081, "LO", "BranchOfService", 'X'},
    {0x00101090, "LO", "MedicalRecordLocator", 'X'},
    {0x00101100, "SQ", "ReferencedPatientPhotoSequence", 'X'},
    {0x00102000, "LO", "MedicalAlerts", 'X'},
    {0x00102110, "LO", "Allergies", 'X'},
    {0x00102150, "LO", "CountryOfResidence", 'X'},
    {0x00102152, "LO", "RegionOfResidence", 'X'},
    {0x00102154, "SH", "PatientTelephoneNumbers", 'X'},
    {0x00102155, "LT", "PatientTelecomInformation", 'X'},
    {0x00102160, "SH", "EthnicGroup", 'X'},
    {0x00102180, "SH", "Occupation", 'X'},
    {0x001021A0, "CS", "SmokingStatus", 'X'},
    {0x001021B0, "LT", "AdditionalPatientHistory", 'X'},
    {0x001021C0, "US", "PregnancyStatus", 'X'},
    {0x001021D0, "DA", "LastMenstrualDate", 'X'},
    {0x001021F0, "LO", "PatientReligiousPreference", 'X'},
    {0x00102203, "CS", "PatientSexNeutered", 'Z'},
    {0x00102297, "PN", "ResponsiblePerson", 'X'},
    {0x00102299, "LO", "ResponsibleOrganization", 'X'},
    {0x00104000, "LT", "PatientComments", 'X'},

    {0x00120062, "CS", "PatientIdentityRemoved", 0},
    {0x00120063, "LO", "DeidentificationMethod", 0},
    {0x00120064, "SQ", "DeidentificationMethodCodeSequence", 0},

    {0x00180010, "LO", "ContrastBolusAgent", 'Z'},
    {0x00180015, "CS", "BodyPartExamined", 0},
    {0x00180050, "DS", "SliceThickness", 0},
    {0x00181000, "LO", "DeviceSerialNumber", 'X'},
    {0x00181002, "UI", "DeviceUID", 'U'},
    {0x00181004, "LO", "PlateID", 'X'},
    {0x00181005, "LO", "GeneratorID", 'X'},
    {0x00181007, "LO", "CassetteID", 'X'},
    {0x0018100B, "UI", "ManufacturerDeviceClassUID", 'U'},
    {0x00181030, "LO", "ProtocolName", 'X'},
    {0x00181200, "DA", "DateOfLastCalibration", 'X'},
    {0x00181201, "TM", "TimeOfLastCalibration", 'X'},
    {0x00181400, "LO", "AcquisitionDeviceProcessingDescription", 'X'},
    {0x00184000, "LT", "AcquisitionComments", 'X'},
    {0x0018700A, "SH", "DetectorID", 'X'},
    {0x00189074, "DT", "FrameAcquisitionDateTime", 'X'},
    {0x00189151, "DT", "FrameReferenceDateTime", 'X'},
    {0x00189424, "LT", "AcquisitionProtocolDescription", 'X'},
    {0x0018A003, "ST", "ContributionDescription", 'X'},

    {0x0020000D, "UI", "StudyInstanceUID", 'U'},
    {0x0020000E, "UI", "SeriesInstanceUID", 'U'},
    {0x00200010, "SH", "StudyID", 'Z'},
    {0x00200011, "IS", "SeriesNumber", 0},
    {0x00200013, "IS", "InstanceNumber", 0},
    {0x00200032, "DS", "ImagePositionPatient", 0},
    {0x00200037, "DS", "ImageOrientationPatient", 0},
    {0x00200052, "UI", "FrameOfReferenceUID", 'U'},
    {0x00200200, "UI", "SynchronizationFrameOfReferenceUID", 'U'},
    {0x00203401, "CS", "ModifyingDeviceID", 'X'},
    {0x00203404, "LO", "ModifyingDeviceManufacturer", 'X'},
    {0x00203406, "LO", "ModifiedImageDescription", 'X'},
    {0x00204000, "LT", "ImageComments", 'X'},
    {0x00209158, "LT", "FrameComments", 'X'},
    {0x00209161, "UI", "ConcatenationUID", 'U'},
    {0x00209164, "UI", "DimensionOrganizationUID", 'U'},

    {0x00280002, "US", "SamplesPerPixel", 0},
    {0x00280004, "CS", "PhotometricInterpretation", 0},
    {0x00280008, "IS", "NumberOfFrames", 0},
    {0x00280010, "US", "Rows", 0},
    {0x00280011, "US", "Columns", 0},
    {0x00280030, "DS", "PixelSpacing", 0},
    {0x00280100, "US", "BitsAllocated", 0},
    {0x00280101, "US", "BitsStored", 0},
    {0x00280102, "US", "HighBit", 0},
    {0x00280103, "US", "PixelRepresentation", 0},
    {0x00280301, "CS", "BurnedInAnnotation", 0},
    {0x00280303, "CS", "LongitudinalTemporalInformationModified", 0},
    {0x00281050, "DS", "WindowCenter", 0},
    {0x00281051, "DS", "WindowWidth", 0},
    {0x00281052, "DS", "RescaleIntercept", 0},
    {0x00281053, "DS", "RescaleSlope", 0},
    {0x00281199, "UI", "PaletteColorLookupTableUID", 'U'},
    {0x00281214, "UI", "LargePaletteColorLookupTableUID", 'U'},
    {0x00284000, "LT", "ImagePresentationComments", 'X'},

    {0x00320012, "LO", "StudyIDIssuer", 'X'},
    {0x00321020, "LO", "ScheduledStudyLocation", 'X'},
    {0x00321021, "AE", "ScheduledStudyLocationAETitle", 'X'},
    {0x00321030, "LO", "ReasonForStudy", 'X'},
    {0x00321032, "PN", "RequestingPhysician", 'X'},
    {0x00321033, "LO", "RequestingService", 'X'},
    {0x00321060, "LO", "RequestedProcedureDescription", 'Z'},
    {0x00321064, "SQ", "RequestedProcedureCodeSequence", 'Z'},
    {0x00321070, "LO", "RequestedContrastAgent", 'X'},
    {0x00324000, "LT", "StudyComments", 'X'},

    {0x00380010, "LO", "AdmissionID", 'X'},
    {0x00380014, "SQ", "IssuerOfAdmissionIDSequence", 'X'},
    {0x00380020, "DA", "AdmittingDate", 'X'},
    {0x00380021, "TM", "AdmittingTime", 'X'},
    {0x00380050, "LO", "SpecialNeeds", 'X'},
    {0x00380060, "LO", "ServiceEpisodeID", 'X'},
    {0x00380062, "LO", "ServiceEpisodeDescription", 'X'},
    {0x00380300, "LO", "CurrentPatientLocation", 'X'},
    {0x00380400, "LO", "PatientInstitutionResidence", 'X'},
    {0x00380500, "LO", "PatientState", 'X'},
    {0x00384000, "LT", "VisitComments", 'X'},

    {0x00400001, "AE", "ScheduledStationAETitle", 'X'},
    {0x00400002, "DA", "ScheduledProcedureStepStartDate", 'X'},
    {0x00400003, "TM", "ScheduledProcedureStepStartTime", 'X'},
    {0x00400004, "DA", "ScheduledProcedureStepEndDate", 'X'},
    {0x00400005, "TM", "ScheduledProcedureStepEndTime", 'X'},
    {0x00400006, "PN", "ScheduledPerformingPhysicianName", 'X'},
    {0x00400007, "LO", "ScheduledProcedureStepDescription", 'X'},
    {0x00400009, "SH", "ScheduledProcedureStepID", 'X'},
    {0x0040000B, "SQ", "ScheduledPerformingPhysicianIdentificationSequence", 'X'},
    {0x00400010, "SH", "ScheduledStationName", 'X'},
    {0x00400011, "SH", "ScheduledProcedureStepLocation", 'X'},
    {0x00400012, "LO", "PreMedication", 'X'},
    {0x00400100, "SQ", "ScheduledProcedureStepSequence", 'X'},
    {0x00400241, "AE", "PerformedStationAETitle", 'X'},
    {0x00400242, "SH", "PerformedStationName", 'X'},
    {0x00400243, "SH", "PerformedLocation", 'X'},
    {0x00400244, "DA", "PerformedProcedureStepStartDate", 'X'},
    {0x00400245, "TM", "PerformedProcedureStepStartTime", 'X'},
    {0x00400250, "DA", "PerformedProcedureStepEndDate", 'X'},
    {0x00400251, "TM", "PerformedProcedureStepEndTime", 'X'},
    {0x00400253, "SH", "PerformedProcedureStepID", 'X'},
    {0x00400254, "LO", "PerformedProcedureStepDescription", 'X'},
    {0x00400260, "SQ", "PerformedProtocolCodeSequence", 0},
    {0x00400275, "SQ", "RequestAttributesSequence", 'X'},
    {0x00400280, "ST", "CommentsOnThePerformedProcedureStep", 'X'},
    {0x00400555, "SQ", "AcquisitionContextSequence", 0},
    {0x00401001, "SH", "RequestedProcedureID", 'X'},
    {0x00401004, "LO", "PatientTransportArrangements", 'X'},
    {0x00401005, "LO", "RequestedProcedureLocation", 'X'},
    {0x00401010, "PN", "NamesOfIntendedRecipientsOfResults", 'X'},
    {0x00401011, "SQ", "IntendedRecipientsOfResultsIdentificationSequence", 'X'},
    {0x00401102, "ST", "PersonAddress", 'X'},
    {0x00401103, "LO", "PersonTelephoneNumbers", 'X'},
    {0x00401400, "LT", "RequestedProcedureComments", 'X'},
    {0x00402001, "LO", "ReasonForTheImagingServiceRequest", 'X'},
    {0x00402008, "PN", "OrderEnteredBy", 'X'},
    {0x00402009, "SH", "OrderEntererLocation", 'X'},
    {0x00402010, "SH", "OrderCallbackPhoneNumber", 'X'},
    {0x00402016, "LO", "PlacerOrderNumberImagingServiceRequest", 'Z'},
    {0x00402017, "LO", "FillerOrderNumberImagingServiceRequest", 'Z'},
    {0x00402400, "LT", "ImagingServiceRequestComments", 'X'},
    {0x00403001, "LO", "ConfidentialityConstraintOnPatientDataDescription", 'X'},
    {0x0040A027, "LO", "VerifyingOrganization", 'X'},
    {0x0040A073, "SQ", "VerifyingObserverSequence", 'Z'},
    {0x0040A075, "PN", "VerifyingObserverName", 'D'},
    {0x0040A078, "SQ", "AuthorObserverSequence", 'X'},
    {0x0040A07A, "SQ", "ParticipantSequence", 'X'},
    {0x0040A07C, "SQ", "CustodialOrganizationSequence", 'X'},
    {0x0040A088, "SQ", "VerifyingObserverIdentificationCodeSequence", 'Z'},
    {0x0040A123, "PN", "PersonName", 'D'},
    {0x0040A124, "UI", "UID", 'U'},
    {0x0040A730, "SQ", "ContentSequence", 'X'},
    {0x0040DB0C, "UI", "TemplateExtensionOrganizationUID", 'U'},
    {0x0040DB0D, "UI", "TemplateExtensionCreatorUID", 'U'},

    {0x00700001, "SQ", "GraphicAnnotationSequence", 'Z'},
    {0x00700084, "PN", "ContentCreatorName", 'Z'},
    {0x00700086, "SQ", "ContentCreatorIdentificationCodeSequence", 'X'},
    {0x00880140, "UI", "StorageMediaFileSetUID", 'U'},
    {0x00880200, "SQ", "IconImageSequence", 'X'},
    {0x00880904, "LO", "TopicTitle", 'X'},
    {0x00880906, "ST", "TopicSubject", 'X'},
    {0x00880910, "LO", "TopicAuthor", 'X'},
    {0x00880912, "LO", "TopicKeywords", 'X'},
    {0x04000100, "UI", "DigitalSignatureUID", 'X'},
    {0x04000402, "SQ", "ReferencedDigitalSignatureSequence", 'X'},
    {0x04000403, "SQ", "ReferencedSOPInstanceMACSequence", 'X'},
    {0x04000404, "OB", "MAC", 'X'},
    {0x04000550, "SQ", "ModifiedAttributesSequence", 'X'},
    {0x04000561, "SQ", "OriginalAttributesSequence", 'X'},
    {0x30060024, "UI", "ReferencedFrameOfReferenceUID", 'U'},
    {0x300600C2, "UI", "RelatedFrameOfReferenceUID", 'U'},
    {0x300A0013, "UI", "DoseReferenceUID", 'U'},
    {0x4008010C, "PN", "InterpretationAuthor", 'X'},
    {0x40080114, "PN", "PhysicianApprovingInterpretation", 'X'},
    {0x40080119, "PN", "DistributionName", 'X'},
    {0x4008011A, "LO", "DistributionAddress", 'X'},
    {0x40080300, "ST", "Impressions", 'X'},
    {0x40084000, "ST", "ResultsComments", 'X'},
    {0x7FE00010, "OW", "PixelData", 0},
    {0xFFFAFFFA, "SQ", "DigitalSignaturesSequence", 'X'},
    {0xFFFCFFFC, "OB", "DataSetTrailingPadding", 'X'},
};

const QHash<Tag, const Entry *> &index() {
    static const QHash<Tag, const Entry *> table = [] {
        QHash<Tag, const Entry *> built;
        for (const auto &entry : entries)
            built.insert(entry.tag, &entry);
        return built;
    }();
    return table;
}

}

const Entry *lookup(Tag tag) {
    return index().value(tag, nullptr);
}

QByteArray vrFor(Tag tag) {
    if (const Entry *entry = lookup(tag))
        return entry->vr;
    // Private creators are always LO; repeating overlay groups have fixed VRs.
    if ((groupOf(tag) & 1) && elementOf(tag) >= 0x0010 && elementOf(tag) <= 0x00FF)
        return "LO";
    if ((groupOf(tag) & 0xFF00) == 0x6000) {
        if (elementOf(tag) == 0x3000) return "OW";
        if (elementOf(tag) == 0x4000) return "LT";
    }
    return "UN";
}

QString nameFor(Tag tag) {
    if (const Entry *entry = lookup(tag))
        return QString::fromLatin1(entry->keyword);
    if (groupOf(tag) & 1)
        return elementOf(tag) >= 0x0010 && elementOf(tag) <= 0x00FF
                   ? QCoreApplication::translate("anon", "Private creator")
                   : QCoreApplication::translate("anon", "Private tag");
    if ((groupOf(tag) & 0xFF00) == 0x6000 && elementOf(tag) == 0x3000)
        return QStringLiteral("OverlayData");
    if ((groupOf(tag) & 0xFF00) == 0x6000 && elementOf(tag) == 0x4000)
        return QStringLiteral("OverlayComments");
    return QCoreApplication::translate("anon", "Unknown tag");
}

QList<Entry> profileEntries() {
    QList<Entry> list;
    for (const auto &entry : entries)
        if (entry.basic)
            list << entry;
    return list;
}

}
