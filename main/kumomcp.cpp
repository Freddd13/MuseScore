// SPDX-License-Identifier: GPL-2.0-or-later
// A fixed stdio entry point. Keep protocol streams inherited, including EOF.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <cstdio>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QDir bin(QCoreApplication::applicationDirPath());
    const QDir root(bin.filePath("tools/mcp"));
    QFile pointer(root.filePath("current.json"));
    if (!pointer.open(QIODevice::ReadOnly)) {
        std::fputs("KumoMCP: missing tools/mcp/current.json\n", stderr);
        return 2;
    }
    const QString dir = QJsonDocument::fromJson(pointer.readAll()).object().value("directory").toString();
    pointer.close();
    const QString exe = root.filePath(dir + "/MuseScoreMCP.exe");
    if (!QRegularExpression(QStringLiteral("^[0-9]+[.][0-9]+[.][0-9]+$")).match(dir).hasMatch()
        || !QFileInfo(exe).isFile()) {
        std::fputs("KumoMCP: invalid or missing runtime in tools/mcp/current.json\n", stderr);
        return 2;
    }
    QStringList args = QCoreApplication::arguments().mid(1);
    if (!args.contains("--application"))
        args << "--application" << bin.filePath("MuseScore3Evo.exe");
    QProcess child;
    child.setInputChannelMode(QProcess::ForwardedInputChannel);
    child.setProcessChannelMode(QProcess::ForwardedChannels);
    child.start(exe, args);
    if (!child.waitForStarted() || !child.waitForFinished(-1) || child.exitStatus() != QProcess::NormalExit) {
        std::fprintf(stderr, "KumoMCP: %s\n", qPrintable(child.errorString()));
        return 1;
    }
    return child.exitCode();
}
