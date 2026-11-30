QT += core gui quick quickcontrols2 testlib dbus concurrent network
CONFIG += c++20 testcase
DEFINES += SRCDIR=\\\"$$PWD\\\"
TARGET = anon_tests
TEMPLATE = app
# Synthetic specs name only the fields they change.
QMAKE_CXXFLAGS += -Wno-missing-field-initializers

INCLUDEPATH += ../src

HEADERS += \
    ../src/anonymizer.h \
    ../src/backend.h \
    ../src/batch.h \
    ../src/dicom.h \
    ../src/dictionary.h \
    ../src/filepicker.h \
    ../src/theme.h \
    ../src/translator.h

SOURCES += \
    anon_tests.cpp \
    ../src/anonymizer.cpp \
    ../src/backend.cpp \
    ../src/batch.cpp \
    ../src/dicom.cpp \
    ../src/dictionary.cpp \
    ../src/theme.cpp \
    ../src/translator.cpp
