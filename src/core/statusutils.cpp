#include "statusutils.h"
#include "config/config.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QFile>
#include <QDebug>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTextStream>

#ifdef __APPLE__
#include <ApplicationServices/ApplicationServices.h>
#include <CoreGraphics/CoreGraphics.h>
#endif

namespace {

QString readTranscriptionText()
{
    QFile transcriptionFile(TRANSCRIPTION_OUTPUT_PATH);
    if (!transcriptionFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Failed to open transcription file for clipboard copy:" << TRANSCRIPTION_OUTPUT_PATH;
        return {};
    }

    QString text = QString::fromUtf8(transcriptionFile.readAll());
    text.replace('\n', ' ');
    text.replace('\r', ' ');
    return text.trimmed();
}

bool runDetachedPasteHelper(const QString& program, const QStringList& arguments)
{
    if (QStandardPaths::findExecutable(program).isEmpty()) {
        return false;
    }

    return QProcess::startDetached(program, arguments);
}

QString linuxPasteShortcut(bool selectionSupported)
{
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString overrideShortcut = env.value(LINUX_PASTE_SHORTCUT_ENV_VARIABLE).trimmed();
    if (!overrideShortcut.isEmpty()) {
        return overrideShortcut;
    }

    if (selectionSupported) {
        return QStringLiteral("shift+Insert");
    }

    return QStringLiteral("ctrl+shift+v");
}

} // namespace

bool setFileStatus(const QString& status, const QString& errorMessage)
{
    QFile statusFile(STATUS_FILE_PATH);
    if (!statusFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qWarning() << "Failed to open status file for writing:" << STATUS_FILE_PATH;
        return false;
    }

    QTextStream out(&statusFile);
    out << status;
    
    // If this is an error status and there's an error message, add it on the next line
    if (status == STATUS_ERROR && !errorMessage.isEmpty()) {
        out << Qt::endl << errorMessage;
    }
    
    statusFile.close();
    qDebug() << "Status set to:" << status << (errorMessage.isEmpty() ? "" : (" - " + errorMessage));
    return true;
}

void notifyI3Blocks() {
    // Optional integration point for local status bars.
}

void copyTranscriptionToClipboard(bool andPressCtrlV) {
    const QString transcriptionText = readTranscriptionText();
    if (transcriptionText.isEmpty()) {
        qWarning() << "No transcription text available for clipboard copy";
        return;
    }

    bool selectionSupported = false;
    if (QClipboard* clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(transcriptionText, QClipboard::Clipboard);
        selectionSupported = clipboard->supportsSelection();
        if (selectionSupported) {
            clipboard->setText(transcriptionText, QClipboard::Selection);
        }
    } else {
        qWarning() << "Clipboard is not available in this session";
        return;
    }

    qDebug() << "Transcription copied to clipboard";

    if (andPressCtrlV) {
#ifdef __APPLE__
        // Check Accessibility permission
        bool trusted = AXIsProcessTrusted();
        if (!trusted) {
            qWarning() << "Accessibility permission not granted. Cannot simulate ⌘V.";
            qWarning() << "Please grant Accessibility permission in System Preferences > Security & Privacy > Privacy > Accessibility";
            return;
        }
        
        // Post ⌘V key events using Quartz
        CGEventRef cmdDown = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)0x37 /* cmd */, true);
        CGEventSetFlags(cmdDown, kCGEventFlagMaskCommand);
        
        CGEventRef vDown = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)9 /* v key */, true);
        CGEventSetFlags(vDown, kCGEventFlagMaskCommand);
        
        CGEventRef vUp = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)9, false);
        CGEventSetFlags(vUp, kCGEventFlagMaskCommand);
        
        CGEventRef cmdUp = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)0x37, false);
        CGEventSetFlags(cmdUp, kCGEventFlagMaskCommand);
        
        CGEventPost(kCGHIDEventTap, cmdDown);
        QThread::msleep(10); // Small delay between events
        CGEventPost(kCGHIDEventTap, vDown);
        QThread::msleep(10);
        CGEventPost(kCGHIDEventTap, vUp);
        QThread::msleep(10);
        CGEventPost(kCGHIDEventTap, cmdUp);
        
        CFRelease(cmdDown);
        CFRelease(vDown);
        CFRelease(vUp);
        CFRelease(cmdUp);
        
        qDebug() << "⌘V simulated";
#elif defined(__linux__)
        const QString pasteShortcut = linuxPasteShortcut(selectionSupported);
        if (runDetachedPasteHelper("xdotool", {"key", "--clearmodifiers", pasteShortcut})) {
            qDebug() << "Auto-paste simulated with xdotool using" << pasteShortcut;
            return;
        }

        const QString sessionType = QProcessEnvironment::systemEnvironment().value("XDG_SESSION_TYPE").toLower();
        qWarning() << "Auto-paste is unavailable on this Linux session."
                   << "Clipboard copy succeeded."
                   << "Install xdotool for X11 if you need simulated auto-paste."
                   << "Default shortcut:" << pasteShortcut
                   << "Override with" << QStringLiteral("%1=<xdotool key sequence>").arg(LINUX_PASTE_SHORTCUT_ENV_VARIABLE)
                   << "Session type:" << (sessionType.isEmpty() ? QStringLiteral("unknown") : sessionType);
#else
        qWarning() << "Auto-paste is not implemented on this platform. Clipboard copy succeeded.";
#endif
    }
}
