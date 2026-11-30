QT += core gui quick quickcontrols2 testlib dbus svg network
CONFIG += c++17 testcase
TARGET = plasmid_tests
TEMPLATE = app

INCLUDEPATH += ../src
DEFINES += EXAMPLES_DIR=\\\"$$PWD/../examples\\\"

HEADERS += ../src/backend.h ../src/enzymes.h ../src/filepicker.h ../src/maplayout.h ../src/plasmid.h \
    ../src/theme.h ../src/translator.h
SOURCES += plasmid_tests.cpp ../src/backend.cpp ../src/enzymes.cpp ../src/maplayout.cpp ../src/plasmid.cpp ../src/snapgene.cpp \
    ../src/theme.cpp ../src/translator.cpp
RESOURCES += ../src/resources.qrc
