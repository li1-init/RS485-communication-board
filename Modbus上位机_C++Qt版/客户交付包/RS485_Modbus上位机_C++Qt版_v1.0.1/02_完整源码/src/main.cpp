#include "ui/mainwindow.h"

#include <QApplication>
#include <QFile>
#include <QFont>
#include <QIcon>
#include <QStyleFactory>
#include <QTimer>
#include <QDir>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("ModbusMonitorCpp"));
    QApplication::setApplicationDisplayName(
        QStringLiteral("RS485 / Modbus RTU 上位机"));
    QApplication::setOrganizationName(QStringLiteral("ModbusProject"));
    QApplication::setOrganizationDomain(QStringLiteral("example.invalid"));
    QApplication::setApplicationVersion(QStringLiteral(MODBUS_VERSION));
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    app.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 9));
    app.setWindowIcon(QIcon(QStringLiteral(":/modbus.ico")));

    // Preview builds can choose a resource without rebuilding the application.
    // Production always opens with the selected default theme.
    const QString themeFile = app.applicationDirPath()
        + QStringLiteral("/theme-preview.txt");
    QString stylesheetResource = QStringLiteral(":/style.qss");
    QFile themeSelector(themeFile);
    if (themeSelector.open(QIODevice::ReadOnly)) {
        const QString preview = QString::fromUtf8(themeSelector.readAll()).trimmed();
        if (preview == QStringLiteral("teal")
            || preview == QStringLiteral("graphite")
            || preview == QStringLiteral("warm")) {
            stylesheetResource = QStringLiteral(":/style-%1.qss").arg(preview);
        }
    }
    QFile stylesheet(stylesheetResource);
    if (stylesheet.open(QIODevice::ReadOnly)) {
        app.setStyleSheet(QString::fromUtf8(stylesheet.readAll()));
    }

    // 单实例保护：避免用户重复打开两个进程争用同一个串口。
    const QString lockDir = QStandardPaths::writableLocation(
        QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(lockDir);
    QLockFile lockFile(QDir(lockDir).filePath(QStringLiteral("app.lock")));
    lockFile.setStaleLockTime(0);
    if (!lockFile.tryLock(100)) {
        qint64 pid = 0;
        QString hostname;
        QString application;
        lockFile.getLockInfo(&pid, &hostname, &application);
        const QString owner = pid > 0
            ? QStringLiteral("\n锁定进程 PID：%1").arg(pid)
            : QString();
        const auto choice = QMessageBox::question(
            nullptr, QStringLiteral("RS485 / Modbus RTU 上位机"),
            QStringLiteral("程序已经在运行，或上次异常退出后留下了残留锁。%1\n\n"
                           "如果任务管理器中没有 ModbusMonitor.exe，是否清理残留锁并重试？")
                .arg(owner),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (choice != QMessageBox::Yes
            || !lockFile.removeStaleLockFile()
            || !lockFile.tryLock(100)) {
            QMessageBox::information(
                nullptr, QStringLiteral("RS485 / Modbus RTU 上位机"),
                QStringLiteral("程序已经在运行，请勿重复打开。"));
            return 0;
        }
    }

    ui::MainWindow window;
    window.show();
    if (app.arguments().contains(QStringLiteral("--demo"))) {
        QTimer::singleShot(150, &window, &ui::MainWindow::startDemo);
    }
    return app.exec();
}
