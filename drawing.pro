QT       += core gui network concurrent

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

CONFIG += c++17

DEFINES += QT_DEPRECATED_WARNINGS

# 禁用特定的编译器警告
gcc|clang: QMAKE_CXXFLAGS += -Wno-int-in-bool-context

# ---------------------------------------------------------------------------
# 内存检测（AddressSanitizer，可选启用）
# 启用方式：qmake "CONFIG+=asan"  然后  mingw32-make（Linux/macOS 用 make）
#   - Linux / macOS：本机 gcc/clang 自带 libasan，直接可用。
#   - Windows MinGW：需使用带 libasan 的工具链（MSYS2 或 winlibs 的 MinGW-w64）。
#     Qt 自带的 mingw1120_64 / mingw1510_64（MinGW-Builds 构建）不含 libasan，
#     启用后会报 "cannot find -lasan"。
# 作用：检测堆越界、use-after-free、双重释放、栈越界等内存错误。
# ---------------------------------------------------------------------------
asan {
    QMAKE_CFLAGS   += -fsanitize=address -fno-omit-frame-pointer -g
    QMAKE_CXXFLAGS += -fsanitize=address -fno-omit-frame-pointer -g
    QMAKE_LFLAGS   += -fsanitize=address
    message("AddressSanitizer enabled: -fsanitize=address -fno-omit-frame-pointer")
}

RC_ICONS=./icon/FlatUiPicture.ico

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000
# disables all the APIs deprecated before Qt 6.0.0


SOURCES += \
    main.cpp \
    QCustomImage.cpp \
    mainwindow.cpp \
    Logger.cpp \
    notification_window.cpp \
    screenshottool.cpp \
    size_dialog.cpp \
    language_selection_dialog.cpp \
    lama_inpainter.cpp \
    text_to_image_agent.cpp \
    ai_image_chat_dialog.cpp \
    batch_image_translate_widget.cpp \
    text_item.cpp

HEADERS += \
    QCustomImage.h \
    mainwindow.h \
    Logger.hpp \
    notification_window.h \
    screenshottool.h \
    size_dialog.h \
    enum_mappings.h \
    language_selection_dialog.h \
    tessdata_utils.h \
    lama_inpainter.h \
    text_to_image_agent.h \
    ai_image_chat_dialog.h \
    batch_image_translate_widget.h \
    text_item.h

# LaMa 图像修复依赖的 ONNX Runtime（头文件已随工程放置，各平台均能定位）
INCLUDEPATH += $$PWD/third_party/onnxruntime/include

unix {
    packagesExist(opencv4) {
        CONFIG += link_pkgconfig
        PKGCONFIG += opencv4
        DEFINES += OCR_HAVE_OPENCV
    }
}

win32 {
    # Windows 发行包使用仓库中的 Tesseract DLL。
    INCLUDEPATH += $$PWD/bin/include
    LIBS += -L$$PWD/bin -ltesseract55 -lDwmapi -lgdi32 -luser32

    # LaMa 图像修复：链接 ONNX Runtime（Windows 发行包）
    LIBS += -L$$PWD/third_party/onnxruntime/lib -lonnxruntime
    DEFINES += OCR_HAVE_ONNXRUNTIME
}

freebsd {
    CONFIG += link_pkgconfig
    PKGCONFIG += tesseract

    FREEBSD_DEPS_ROOT = $$PWD/bin/freebsd/15/amd64/root
    !exists($$FREEBSD_DEPS_ROOT/usr/local/lib): error("Run scripts/build-freebsd.sh to prepare FreeBSD runtime dependencies.")

    QMAKE_LFLAGS += -Wl,-rpath,'\$$ORIGIN/lib'
    QMAKE_POST_LINK += $$quote(sh "$$PWD/scripts/bundle-freebsd-runtime.sh" "$$OUT_PWD" "$$FREEBSD_DEPS_ROOT")
}

unix:!win32:!freebsd {
    # Linux/macOS 使用本机安装的 Tesseract。
    CONFIG += link_pkgconfig
    PKGCONFIG += tesseract

    QMAKE_POST_LINK += $$quote(sh "$$PWD/scripts/copy-tessdata.sh" "$$OUT_PWD" && cp -f "$$PWD/scripts/run-drawing.sh" "$$OUT_PWD/run-drawing.sh" && chmod +x "$$OUT_PWD/run-drawing.sh")
    linux {
        # LaMa 图像修复：链接 ONNX Runtime，并把模型与动态库拷贝到输出目录
        LIBS += -L$$PWD/third_party/onnxruntime/lib -lonnxruntime -lwebp
        DEFINES += OCR_HAVE_ONNXRUNTIME
        DEFINES += OCR_HAVE_WEBP
        QMAKE_LFLAGS += -Wl,-rpath,\\\$$ORIGIN/lib

        QMAKE_POST_LINK += $$quote( && sh "$$PWD/scripts/copy-qt-svg-runtime.sh" "$$OUT_PWD" "$$[QT_INSTALL_LIBS]" "$$[QT_INSTALL_PLUGINS]")
        QMAKE_POST_LINK += $$quote( && sh "$$PWD/scripts/copy-lama-assets.sh" "$$OUT_PWD")
    }
    !contains(CONFIG, skip_translation_assets) {
        QMAKE_POST_LINK += $$quote( && sh "$$PWD/scripts/prepare-translation-assets.sh" "$$OUT_PWD")
    }
}

win32 {
    CONFIG(debug, debug|release) {
        DEPLOY_DIR = $$OUT_PWD/debug
    }
    CONFIG(release, debug|release) {
        DEPLOY_DIR = $$OUT_PWD/release
    }
    QMAKE_POST_LINK += $$quote(powershell -NoProfile -ExecutionPolicy Bypass -File "$$PWD\\scripts\\copy-tessdata.ps1" "$$DEPLOY_DIR")
    QMAKE_POST_LINK += $$quote( && powershell -NoProfile -ExecutionPolicy Bypass -File "$$PWD\\scripts\\copy-lama-assets.ps1" "$$DEPLOY_DIR")
    !contains(CONFIG, skip_translation_assets) {
        QMAKE_POST_LINK += $$quote( && powershell -NoProfile -ExecutionPolicy Bypass -File "$$PWD\\scripts\\prepare-translation-assets.ps1" "$$DEPLOY_DIR" "$$QMAKE_CC" "$$QMAKE_CXX")
    }
}

DISTFILES += $$files($$PWD/bin/tessdata/*.traineddata) \
             $$PWD/bin/tessdata/LICENSE-2.0.txt

FORMS += \
    mainwindow.ui \
    size_dialog.ui

RESOURCES += $$PWD/icon/icon.qrc

DEPENDPATH += $$PWD/bin
