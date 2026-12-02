# organ_console.pro
# 合并 serial_test（直接控制）与 midi_prase（自动演奏），并增加外接 MIDI 实时控制。
QT       += core gui serialport quick qml quickcontrols2 concurrent
CONFIG   += c++17
TEMPLATE = app
TARGET   = organ_console

SOURCES += \
    main.cpp \
    mainwindow.cpp \
    serialclient.cpp \
    keymapping.cpp \
    keystateaggregator.cpp \
    midiparser.cpp \
    ocffile.cpp \
    midiplayer.cpp \
    midiinput.cpp \
    midirecorder.cpp \
    waterfallitem.cpp

HEADERS += \
    mainwindow.h \
    serialclient.h \
    keymapping.h \
    keystateaggregator.h \
    midiparser.h \
    ocffile.h \
    midiplayer.h \
    midiinput.h \
    midirecorder.h \
    waterfallitem.h

RESOURCES += \
    tools.qrc \
    qml.qrc

# 某些环境里 qmake 无法自动列出 qrc 内部文件；显式补上 QML 依赖，
# 避免修改 Main.qml 后只重链接、不重新生成资源。
rcc.depends += $$files($$PWD/qml/*.qml, true)

# Windows 多媒体 MIDI 输入（winmm）
win32: LIBS += -lwinmm
