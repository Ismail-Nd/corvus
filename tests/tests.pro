QT += core gui concurrent network quick testlib
CONFIG += testcase c++17
TEMPLATE = app
TARGET = tst_corvus
include(../src/render/worker.pri)
HEADERS += ../src/renderservice.h
SOURCES += ../src/renderservice.cpp

INCLUDEPATH += ../src
SOURCES += \
    tst_corvus.cpp \
    ../src/backend.cpp \
    ../src/cli.cpp \
    ../src/markdownhighlighter.cpp
HEADERS += \
    ../src/backend.h \
    ../src/cli.h \
    ../src/markdownhighlighter.h

QT += widgets printsupport quickcontrols2 quickdialogs2 dbus

HEADERS += ../src/themestore.h
SOURCES += ../src/themestore.cpp
HEADERS += ../src/workspace.h
SOURCES += ../src/workspace.cpp
HEADERS += ../src/markdownmetadata.h
SOURCES += ../src/markdownmetadata.cpp
HEADERS += ../src/translator.h
SOURCES += ../src/translator.cpp
HEADERS += ../src/noteindex.h
SOURCES += ../src/noteindex.cpp
HEADERS += ../src/noteslibrary.h
SOURCES += ../src/noteslibrary.cpp
HEADERS += ../src/atomicrename.h
HEADERS += ../src/legacy.h
HEADERS += ../src/templates.h
SOURCES += ../src/templates.cpp

# The window tests load qrc:/ icons and catalogs as the app does.
RESOURCES += ../src/resources.qrc
HEADERS += ../src/searchquery.h
SOURCES += ../src/searchquery.cpp
HEADERS += ../src/vaultindex.h
SOURCES += ../src/vaultindex.cpp

HEADERS += ../src/coverrenderer.h
SOURCES += ../src/coverrenderer.cpp
HEADERS += ../src/blockdecorations.h
SOURCES += ../src/blockdecorations.cpp
HEADERS += ../src/tableeditor.h
SOURCES += ../src/tableeditor.cpp
HEADERS += ../src/boarditem.h
SOURCES += ../src/boarditem.cpp
HEADERS += ../src/embedlayout.h
HEADERS += ../src/notecomposer.h
SOURCES += ../src/embedlayout.cpp
SOURCES += ../src/notecomposer.cpp
HEADERS += ../src/frontmatterwriter.h
SOURCES += ../src/frontmatterwriter.cpp

CONFIG += link_pkgconfig
PKGCONFIG += md4c-html
HEADERS += ../src/markdownrenderer.h
HEADERS += ../src/linkpreview.h
HEADERS += ../src/vaultsync.h
SOURCES += ../src/vaultsync.cpp
SOURCES += ../src/linkpreview.cpp
SOURCES += ../src/markdownrenderer.cpp
HEADERS += ../src/snapshots.h
SOURCES += ../src/snapshots.cpp
HEADERS += ../src/graphmodel.h
SOURCES += ../src/graphmodel.cpp
HEADERS += ../src/graphlayout.h
SOURCES += ../src/graphlayout.cpp
HEADERS += ../src/referenceimage.h
SOURCES += ../src/referenceimage.cpp
HEADERS += ../src/graphitem.h
SOURCES += ../src/graphitem.cpp

HEADERS += ../src/homestats.h
HEADERS += ../src/baseyaml.h ../src/basequery.h ../src/baseview.h
SOURCES += ../src/baseyaml.cpp ../src/basequery.cpp ../src/baseview.cpp
SOURCES += ../src/homestats.cpp
qtHaveModule(pdf) {
    QT += pdf
    DEFINES += CORVUS_PDF
    HEADERS += ../src/pdftext.h
    SOURCES += ../src/pdftext.cpp
}
