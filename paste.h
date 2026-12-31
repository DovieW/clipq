#pragma once
#include <QtWidgets>
#ifdef Q_OS_LINUX
#include <sys/stat.h>
#include <unistd.h>
#endif

// Only a fixed paste chord crosses the process boundary. Clipboard bytes stay in Qt.
inline bool sendPaste() {
#ifdef Q_OS_LINUX
    QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtime.isEmpty())
        return false;
    QString socket = runtime + "/.ydotool_socket";
    struct stat st{};
    if (lstat(QFile::encodeName(socket).constData(), &st) != 0 || !S_ISSOCK(st.st_mode) ||
        st.st_uid != getuid() || (st.st_mode & 0077))
        return false;
    QProcess command;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("YDOTOOL_SOCKET", socket);
    command.setProcessEnvironment(env);
    command.start("/usr/bin/ydotool", {"key", "29:1", "47:1", "47:0", "29:0"});
    return command.waitForFinished(1500) && command.exitStatus() == QProcess::NormalExit &&
           command.exitCode() == 0;
#else
    return false;
#endif
}
