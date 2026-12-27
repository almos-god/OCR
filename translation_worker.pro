QT += core
CONFIG += console c++17 release
CONFIG -= app_bundle debug debug_and_release
TEMPLATE = app
TARGET = translation_worker

SOURCES += translation_worker.cpp

isEmpty(TRANSLATION_DEPS_ROOT): error("TRANSLATION_DEPS_ROOT is required.")
isEmpty(TRANSLATION_OUTPUT_DIR): error("TRANSLATION_OUTPUT_DIR is required.")

INCLUDEPATH += $$TRANSLATION_DEPS_ROOT/include
LIBS += -L$$TRANSLATION_DEPS_ROOT/lib \
        -lctranslate2 \
        -lsentencepiece \
        -lfasttext

# OpenMP 并行：每个气泡一个线程并行翻译
QMAKE_CXXFLAGS += -fopenmp
LIBS += -fopenmp

DESTDIR = $$TRANSLATION_OUTPUT_DIR

unix {
    QMAKE_LFLAGS += -Wl,-rpath,'\\\$$ORIGIN/lib'
    QMAKE_LFLAGS += -pthread
}
