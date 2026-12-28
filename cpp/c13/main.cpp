#include "mainwindow.h"

#include <optional>
#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QLockFile>
#include <QMessageBox>
#include <QMutex>
#include <QOpenGLContext>
#include <QStandardPaths>
#include <QSurfaceFormat>

static QtMessageHandler originalHandler = nullptr;
static QFile logToFileHandle;
static QMutex logToFileLock;

static void logToFile(QtMsgType type, const QMessageLogContext &context, const QString &msg) {
    // https://doc.qt.io/qt-6/qtlogging.html
    QString message = qFormatLogMessage(type, context, msg);
    logToFileLock.lock();
    logToFileHandle.write(qPrintable(message));
    logToFileHandle.write("\n");
    logToFileHandle.flush();
    logToFileLock.unlock();

    if (originalHandler) {
        originalHandler(type, context, msg);
    }
}

static void loadQrcFonts() {
    // In theory these loads aren't fallible as these fonts are packed into the executable
    // Sync this list with assets.qrc
    QFontDatabase::addApplicationFont(":/fonts/B612/B612-Bold.ttf");
    QFontDatabase::addApplicationFont(":/fonts/B612/B612-BoldItalic.ttf");
    QFontDatabase::addApplicationFont(":/fonts/B612/B612-Italic.ttf");
    QFontDatabase::addApplicationFont(":/fonts/B612/B612-Regular.ttf");

    QFontDatabase::addApplicationFont(":/fonts/B612_Mono/B612Mono-Bold.ttf");
    QFontDatabase::addApplicationFont(":/fonts/B612_Mono/B612Mono-BoldItalic.ttf");
    QFontDatabase::addApplicationFont(":/fonts/B612_Mono/B612Mono-Italic.ttf");
    QFontDatabase::addApplicationFont(":/fonts/B612_Mono/B612Mono-Regular.ttf");
}

int main(int argc, char *argv[]) {
    QApplication a(argc, argv);

    // Non-localizable name for generating filesystem paths
    QApplication::setApplicationName("c13-dscr-client");
    // Disable Qt's disk shader cache, which appears to cache one trivial blit shader when a GL context is created
    QApplication::setAttribute(Qt::AA_DisableShaderDiskCache);

    QCommandLineParser clp;
    clp.addHelpOption();
    clp.addVersionOption();
    // QCommandLineOption langOption("lang", "Set the startup <locale> of the application.", "locale");
    QCommandLineOption dataOption("data", "Store application data, including dictionary and messages in <dir>.", "dir");
    QCommandLineOption quitOption("quit", "Quit the application before connecting to the network or opening the main window.");
    QCommandLineOption importDictionaryOption("dictionary-import", "Import a DICTIONARY-1.save-formatted file from <path>.", "path");
    QCommandLineOption exportDictionaryOption("dictionary-export", "Export a DICTIONARY-1.save-formatted file to <path>.", "path");
    QCommandLineOption callsignOption("set-callsign", "Set the <callsign> number to use, in base 8 digits.", "callsign");
    QCommandLineOption serverOption("set-url", "Set the <url> of the relay server.", "url");
    clp.addOptions({
        // langOption,
        dataOption,
        quitOption,
        importDictionaryOption,
        exportDictionaryOption,
        callsignOption,
        serverOption,
    });

    clp.process(a);

    // Localizable name displayed on app windows
    QApplication::setApplicationDisplayName("C13");

    QDir appDataRoot;
    if(clp.isSet(dataOption)) {
        // make at most one directory level
        QString dataOptionValue = clp.value(dataOption);
        appDataRoot = dataOptionValue;
        if(dataOptionValue.isEmpty() || (!appDataRoot.exists() && !QDir().mkdir(dataOptionValue))) {
            qCritical() << "Failed to access or create C13's application data directory.";
            QMessageBox::critical(nullptr, "C13", "Failed to access or create C13's application data directory.");
            return 1;
        }
    } else {
        QDir appExecRoot = QDir(QApplication::applicationDirPath());
        if(QFileInfo(appExecRoot.filePath("c13-portable-data")).isDir()) {
            appDataRoot = appExecRoot.filePath("c13-portable-data");
        } else {
#ifdef Q_OS_MACOS
            bool expectedAppBundleHierarchy = false;
            if(appExecRoot.dirName().compare("MacOS", Qt::CaseInsensitive) == 0) {
                appExecRoot.cdUp();
                if(appExecRoot.dirName().compare("Contents", Qt::CaseInsensitive) == 0) {
                    appExecRoot.cdUp();
                    if(appExecRoot.dirName().endsWith(".app", Qt::CaseInsensitive)) {
                        appExecRoot.cdUp();
                        expectedAppBundleHierarchy = true;
                    }
                }
            }
            if(expectedAppBundleHierarchy && QFileInfo(appExecRoot.filePath("c13-portable-data")).isDir()) {
                appDataRoot = appExecRoot.filePath("c13-portable-data");
            } else
#endif
            {
                QString appLocalDataPath = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
                if(appLocalDataPath.isEmpty()) {
                    qCritical() << "Failed to determine C13's application data directory.";
                    QMessageBox::critical(nullptr, "C13", "Failed to determine C13's application data directory.");
                    return 1;
                }
                appDataRoot = QDir(appLocalDataPath);
                // make directory along with parents
                if(!appDataRoot.mkpath(".")) {
                    qCritical() << "Failed to access or create C13's application data directory.";
                    QMessageBox::critical(nullptr, "C13", "Failed to access or create C13's application data directory.");
                    return 1;
                }
            }
        }
    }

    // Perform initial styling
    QApplication::setStyle("fusion");
    a.setStyleSheet(R"(
        QWidget { background: #001405; color: #0CED45; selection-background-color: #0CED45; selection-color: #001405; border-radius: 6px; }
        QTextEdit, QTextBrowser, QListView, QLineEdit, QPlainTextEdit, QPushButton, QToolButton { border: 1px solid #086921; }
        QToolButton:checked { background: #0CED45; color: #001405 }
        QScrollBar { background: #001405; }
        QScrollBar::handle { background: #086921; border-radius: 3px; min-height: 20px; }
        QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
        QSplitter::handle { background: #086921; }
        QSplitter::handle:hover { background: #0DA635; }
        QSplitter::handle:pressed { background: #0CED45; }
    )");
    loadQrcFonts();
    QApplication::setFont(QFont("B612 Mono", 11));

    // c13.lock protects against concurrent app launches mutually clobbering c13.log and c13.sqlite3
    // Writing the lock file also verifies whether the given data directory is writable.
    QLockFile processLock(appDataRoot.filePath("c13.lock"));
    if(!processLock.tryLock()) {
        qCritical() << "Could not acquire c13.lock. Maybe another instance of C13 is already running?";
        QMessageBox::critical(nullptr, "C13", "Could not acquire c13.lock. Maybe another instance of C13 is already running?");
        return 1;
    }

    // Try to open a log file
    logToFileHandle.setFileName(appDataRoot.filePath("c13.log"));
    if(logToFileHandle.open(QIODevice::WriteOnly | QIODevice::Text)) {
        originalHandler = qInstallMessageHandler(&logToFile);
    } else {
        qWarning() << "Could not open c13.log for writing. The default log handler will be used.";
    }

    // Initialize the core
    MainCore c;
    MainCore::LaunchOptions launchOptions {
        appDataRoot.path(),
        "c13.sqlite3",
        "c13-messages.sqlite3",
        clp.isSet(importDictionaryOption) ? std::make_optional(clp.value(importDictionaryOption)) : std::nullopt,
        clp.isSet(exportDictionaryOption) ? std::make_optional(clp.value(exportDictionaryOption)) : std::nullopt,
        clp.isSet(callsignOption) ? std::make_optional(QString(clp.value(callsignOption)).toLongLong(nullptr, 8)) : std::nullopt,
        clp.isSet(serverOption) ? std::make_optional(clp.value(serverOption)) : std::nullopt,
    };
    if(!c.open(launchOptions)) {
        // TODO give more context around the error (newer schema, error preparing statements, etc.)
        qCritical() << "Could not load or create C13's database.";
        QMessageBox::critical(nullptr, "C13", "Could not load or create C13's database.");
        return 1;
    }

    if(clp.isSet(quitOption)) {
        return 0;
    }

    // Set global OpenGL parameters
    // https://doc.qt.io/qt-6/qopenglwidget.html
    QSurfaceFormat format;
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);

    // Initialize and show the main window
    MainWindow w(&c);
    w.show();

    return QApplication::exec();
}
