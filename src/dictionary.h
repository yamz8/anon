#pragma once

#include "dicom.h"

// Every tag in the DICOM data dictionary (PS3.6) by name and VR, with the
// action the PS3.15 Basic Application Level Confidentiality Profile
// (Table E.1-1) gives it.
namespace dicom::dictionary {

// The profile's action codes, folded to what anon does with them:
// 'X' remove, 'Z' empty, 'D' dummy value, 'U' new UID, 'K' keep.
// Combined codes take the strictest action that keeps the file valid:
// X/Z and Z/D empty the attribute, X/D and X/Z/D remove it. X/Z/U*
// sequences are kept with the UIDs inside them replaced, and a dummy UID is
// a new UID.
struct Entry {
    Tag tag;
    char vr[3];
    const char *keyword;
    char basic;
};

const Entry *lookup(Tag tag);
QByteArray vrFor(Tag tag);
QString nameFor(Tag tag);
// True for attributes the PS3.15 longitudinal date options list. Birth date
// is not among them: those options do not retain it.
bool longitudinal(Tag tag);
// Every entry with a profile action, for documentation and tests.
QList<Entry> profileEntries();

}
