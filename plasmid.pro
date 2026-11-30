QT += core gui qml quick quickcontrols2 dbus svg network

CONFIG += c++17 release
TARGET = plasmid
TEMPLATE = app

HEADERS += \
    src/backend.h \
    src/cli.h \
    src/enzymes.h \
    src/filepicker.h \
    src/maplayout.h \
    src/mapitem.h \
    src/plasmid.h \
    src/portalfilepicker.h \
    src/stripitem.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/main.cpp \
    src/backend.cpp \
    src/cli.cpp \
    src/enzymes.cpp \
    src/maplayout.cpp \
    src/mapitem.cpp \
    src/plasmid.cpp \
    src/snapgene.cpp \
    src/portalfilepicker.cpp \
    src/stripitem.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc
