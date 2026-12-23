QT += core gui qml quick network

TEMPLATE = app
TARGET = MapsApp

CONFIG += c++11
CONFIG -= app_bundle

INCLUDEPATH += $$PWD/include

LIBS += -llaf-core -llaf-window

SOURCES += \
    src/main.cpp \
    src/MapsBackend.cpp \
    src/MapsTls.cpp

HEADERS += \
    src/MapsBackend.h \
    src/MapsTls.h

RESOURCES += \
    qml.qrc
