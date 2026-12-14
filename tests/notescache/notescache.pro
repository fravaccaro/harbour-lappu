TEMPLATE = app
TARGET = tst_notescache

QT += testlib sql
CONFIG += c++11 console testcase
CONFIG -= app_bundle

INCLUDEPATH += $$PWD/../../src

SOURCES += \
    tst_notescache.cpp \
    $$PWD/../../src/lappu/notescache.cpp \
    $$PWD/../../src/lappu/url.cpp

HEADERS += \
    $$PWD/../../src/lappu/notescache.h \
    $$PWD/../../src/lappu/types.h \
    $$PWD/../../src/lappu/url.h
