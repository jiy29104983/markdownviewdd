TEMPLATE = lib
TARGET = markdownviewdd
CONFIG += c++14 release warn_on
QT += core gui widgets
win32:LIBS += -lversion

INCLUDEPATH += \
    $$PWD/src

SOURCES += \
    src/document_style.cpp \
    src/preview_decorations.cpp \
    src/prose_decorations.cpp \
    src/preview_assets.cpp \
    src/code_highlighter.cpp \
    src/diagnostics.cpp \
    src/source_navigation.cpp \
    src/code_block_index.cpp \
    src/code_block_tools.cpp \
    src/html_export.cpp \
    src/heading_index.cpp \
    src/heading_outline.cpp \
    src/preview_search.cpp \
    src/host_adapter.cpp \
    src/saved_markdown_font.cpp \
    src/markdown_preview_dock.cpp \
    src/plugin_exports.cpp \
    src/preview_controller.cpp

HEADERS += \
    src/document_style.h \
    src/preview_geometry.h \
    src/preview_decorations.h \
    src/prose_decorations.h \
    src/preview_assets.h \
    src/code_highlighter.h \
    src/preview_theme.h \
    src/diagnostics.h \
    src/source_navigation.h \
    src/code_block_index.h \
    src/code_block_tools.h \
    src/html_export.h \
    src/markdown_blocks.h \
    src/heading_index.h \
    src/heading_outline.h \
    src/preview_search.h \
    src/host_adapter.h \
    src/saved_markdown_font.h \
    src/markdown_preview_dock.h \
    src/ndd_plugin_api.h \
    src/preview_controller.h \
    src/preview_status.h \
    src/preview_ui.h \
    src/reading_settings.h

RESOURCES += resources/markdownview.qrc

DEFINES += NDD_MARKDOWN_VIEW_VERSION=\\\"0.3.1\\\"

win32 {
    DEFINES += UNICODE _UNICODE
    QMAKE_CXXFLAGS += /utf-8
    DESTDIR = $$PWD/build/plugin
}
