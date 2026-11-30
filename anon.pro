QT += core gui qml quick quickcontrols2 dbus concurrent network

CONFIG += c++17 release
TARGET = anon
TEMPLATE = app

HEADERS += \
    src/anonymizer.h \
    src/backend.h \
    src/batch.h \
    src/cli.h \
    src/dicom.h \
    src/dictionary.h \
    src/filepicker.h \
    src/portalfilepicker.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/main.cpp \
    src/anonymizer.cpp \
    src/backend.cpp \
    src/batch.cpp \
    src/cli.cpp \
    src/dicom.cpp \
    src/dictionary.cpp \
    src/portalfilepicker.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc
