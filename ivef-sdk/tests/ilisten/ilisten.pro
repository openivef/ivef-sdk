######################################################################
# Create test executable for receive error handling of ilisten
######################################################################
include(../tests.pri)

DESTDIR = bin
MOC_DIR = ./tmp/moc
OBJECTS_DIR = ./tmp/obj

ILISTEN_DIR = ../../examples/ilisten

TEMPLATE = app
TARGET = testilisten
CONFIG += console
DEPENDPATH += . src $$ILISTEN_DIR/include $$ILISTEN_DIR/src
INCLUDEPATH += $$ILISTEN_DIR/include

# include the IVEF Qt library
INCLUDEPATH += $$IVEF_BUILD_DIR/targets/qt/include

QT += network xml
macx {
   CONFIG -= app_bundle
   LIBS += -F$$IVEF_BUILD_DIR/targets/qt/lib -framework ivef
} else {
   LIBS += -L$$IVEF_BUILD_DIR/targets/qt/lib -livef1
}

# Input
# HAVE_ZLIB is deliberately not defined: this copy of the stream handler is used to
# test a slipstream request in a build without zlib. All other tests run the real ilisten.
HEADERS += $$ILISTEN_DIR/include/ivefstreamhandler.h
SOURCES += $$ILISTEN_DIR/src/ivefstreamhandler.cpp \
           ./src/main.cpp
