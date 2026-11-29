/**
 * @file main.cpp
 * @brief 程序入口：创建 QGuiApplication、纯 QObject 后端与 QML 引擎。
 */

#include "mainwindow.h"
#include "waterfallitem.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QUrl>
#include <cstdlib>
#include <QtQml>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("organ_console"));
    app.setOrganizationName(QStringLiteral("shengxuejisuan"));

    // Windows 原生样式不允许改 Button/CheckBox 的 background；改用 Basic 才能自定义外观。
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    qmlRegisterType<WaterfallItem>("Organ", 1, 0, "WaterfallItem");

    MainWindow backend;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("console"), &backend);
    const QUrl mainUrl(QStringLiteral("qrc:/qml/Main.qml"));
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &app,
                     [mainUrl](QObject *object, const QUrl &url) {
        if (!object && url == mainUrl) {
            QCoreApplication::exit(EXIT_FAILURE);
        }
    }, Qt::QueuedConnection);
    engine.load(mainUrl);
    if (engine.rootObjects().isEmpty()) {
        return EXIT_FAILURE;
    }
    // 隐藏的 MainWindow 永远拿不到键盘焦点，直接把 QML 顶层窗口的按键接过来。
    backend.attachKeyHandler(engine.rootObjects().constFirst());
    return app.exec();
}
