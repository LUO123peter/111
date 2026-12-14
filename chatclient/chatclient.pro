QT += core gui widgets network

CONFIG += c++17
TEMPLATE = app
TARGET = chatclient

INCLUDEPATH += $$PWD/../shared

SOURCES += \
    main.cpp \
    chatclient.cpp \
    clientwindow.cpp

HEADERS += \
    chatclient.h \
    clientwindow.h
