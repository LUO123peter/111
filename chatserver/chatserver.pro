QT += core gui widgets network

CONFIG += c++17
TEMPLATE = app
TARGET = chatserver

INCLUDEPATH += $$PWD/../shared

SOURCES += \
    main.cpp \
    chatserver.cpp \
    clientsession.cpp \
    serverwindow.cpp

HEADERS += \
    chatserver.h \
    clientsession.h \
    serverwindow.h
