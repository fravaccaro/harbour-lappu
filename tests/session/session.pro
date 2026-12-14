TEMPLATE = app
TARGET = tst_sessionaccounts

QT += testlib network sql
CONFIG += c++11 console testcase
CONFIG -= app_bundle

INCLUDEPATH += $$PWD/../../src $$PWD/../../src/lappu $$PWD/../stubs

SOURCES += \
    tst_sessionaccounts.cpp \
    $$PWD/../stubs/secretsstore.cpp \
    $$PWD/../../src/lappu/config.cpp \
    $$PWD/../../src/lappu/httpclient.cpp \
    $$PWD/../../src/lappu/loginflow.cpp \
    $$PWD/../../src/lappu/notesapi.cpp \
    $$PWD/../../src/lappu/notescache.cpp \
    $$PWD/../../src/lappu/notesmodel.cpp \
    $$PWD/../../src/lappu/qownnotesapi.cpp \
    $$PWD/../../src/lappu/session.cpp \
    $$PWD/../../src/lappu/sharedtext.cpp \
    $$PWD/../../src/lappu/url.cpp

HEADERS += \
    $$PWD/../../src/lappu/config.h \
    $$PWD/../../src/lappu/httpclient.h \
    $$PWD/../../src/lappu/loginflow.h \
    $$PWD/../../src/lappu/notesapi.h \
    $$PWD/../../src/lappu/notescache.h \
    $$PWD/../../src/lappu/notesmodel.h \
    $$PWD/../../src/lappu/qownnotesapi.h \
    $$PWD/../../src/lappu/secretsstore.h \
    $$PWD/../../src/lappu/session.h \
    $$PWD/../../src/lappu/sharedtext.h \
    $$PWD/../../src/lappu/types.h \
    $$PWD/../../src/lappu/url.h
