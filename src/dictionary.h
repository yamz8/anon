#pragma once

#include "dicom.h"

// The tags anon knows by name: every attribute in the PS3.15 Basic
// Application Level Confidentiality Profile (Table E.1-1) with its action,
// plus the common ones implicit VR files need a value representation for.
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
// Every entry with a profile action, for documentation and tests.
QList<Entry> profileEntries();

}
