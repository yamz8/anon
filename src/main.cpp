// anon — removes protected health information from DICOM files before they
// are shared, without touching the originals.

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QUrl>
#include <cstdio>

#include "backend.h"
#include "cli.h"
#include "portalfilepicker.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    // anon themes itself, and the GTK platform theme only adds accessibility
    // bus noise and crashes inside GTK when the desktop theme changes.
    qputenv("QT_QPA_PLATFORMTHEME", "generic");

    // Commands draw no window, so they must not need a display, even where
    // the desktop exports QT_QPA_PLATFORM=wayland. Bare anon prints help, as a
    // command line tool should; the launcher runs anon open.
    const bool command = argc == 1 || isCliCommand(QString::fromLocal8Bit(argv[1]));
    if (command)
        qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);
    app.setApplicationName("anon");
    app.setApplicationVersion("0.1.0");

    // Matches the window to anon.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("anon");
    app.setWindowIcon(QIcon::fromTheme("anon"));

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    if (command)
        return runCli(app.arguments());

    QStringList arguments = app.arguments();
    if (arguments.value(1) == QLatin1String("open"))
        arguments.removeAt(1);
    if (arguments.size() > 2) {
        fprintf(stderr, "Usage: anon open [path]\n\n%s\n", qPrintable(cliSummary()));
        return 1;
    }

    QQuickStyle::setStyle("Material");

    Theme theme;
    PortalFilePicker picker;
    Backend backend(&picker);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    if (arguments.size() == 2)
        backend.loadPath(arguments[1]);

    return app.exec();
}
