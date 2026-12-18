TEMPLATE = app
TARGET = corvus-render
QT += gui webenginecore
CONFIG += c++17 release
DESTDIR = ..
SOURCES += worker.cpp
RESOURCES += worker.qrc
