#include "runapp.h"

#include <KApplicationTrader>
#include <KConfigGroup>
#include <KIO/ApplicationLauncherJob>
#include <KIO/CommandLauncherJob>
#include <KIO/Global>
#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenUrlJob>
#include <KProtocolInfo>
#include <KJobUiDelegate>
#include <KService>
#include <KSharedConfig>
#include <KShell>

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrl>

namespace
{
// Windows keeps the last 26 (a to z).
constexpr int historySize = 26;

KConfigGroup historyGroup()
{
    return KSharedConfig::openConfig(QStringLiteral("wildosrunrc"))->group(QStringLiteral("History"));
}

// The Windows names people type into Run, and what each is on Wild OS.
enum class Kind {
    Terminal,
    App,
    Settings,
    Folder,
    TextEditor,
    Calculator,
};

struct Alias {
    const char *name;
    Kind kind;
    // The app's desktop file name, the Settings page or the folder.
    const char *target;
};

const Alias aliases[] = {
    {"cmd", Kind::Terminal, nullptr},
    {"powershell", Kind::Terminal, nullptr},
    {"pwsh", Kind::Terminal, nullptr},
    {"wt", Kind::Terminal, nullptr},
    {"explorer", Kind::App, "org.wildos.files"},
    {"taskmgr", Kind::App, "org.wildos.taskmanager"},
    {"resmon", Kind::App, "org.wildos.taskmanager"},
    {"perfmon", Kind::App, "org.wildos.taskmanager"},
    {"snippingtool", Kind::App, "org.wildos.screenshot"},
    {"notepad", Kind::TextEditor, nullptr},
    {"write", Kind::TextEditor, nullptr},
    {"calc", Kind::Calculator, nullptr},
    {"control", Kind::Settings, "home"},
    {"winver", Kind::Settings, "about"},
    {"msinfo32", Kind::Settings, "about"},
    {"dxdiag", Kind::Settings, "about"},
    {"sysdm.cpl", Kind::Settings, "about"},
    {"devmgmt.msc", Kind::Settings, "hardware"},
    {"hdwwiz.cpl", Kind::Settings, "hardware"},
    {"appwiz.cpl", Kind::Settings, "installedapps"},
    {"ncpa.cpl", Kind::Settings, "networkconnections"},
    {"inetcpl.cpl", Kind::Settings, "networkadvanced"},
    {"desk.cpl", Kind::Settings, "display"},
    {"mmsys.cpl", Kind::Settings, "sound"},
    {"main.cpl", Kind::Settings, "mouse"},
    {"joy.cpl", Kind::Settings, "gamecontrollers"},
    {"bthprops.cpl", Kind::Settings, "bluetooth"},
    {"powercfg.cpl", Kind::Settings, "power"},
    {"timedate.cpl", Kind::Settings, "datetime"},
    {"intl.cpl", Kind::Settings, "language"},
    {"firewall.cpl", Kind::Settings, "firewall"},
    {"wf.msc", Kind::Settings, "firewall"},
    {"netplwiz", Kind::Settings, "otherusers"},
    {"lusrmgr.msc", Kind::Settings, "otherusers"},
    {"diskmgmt.msc", Kind::Settings, "storage"},
    {"cleanmgr", Kind::Settings, "freespace"},
    {"msconfig", Kind::Settings, "startup"},
    {"printui", Kind::Settings, "printers"},
    {"shell:desktop", Kind::Folder, "desktop"},
    {"shell:downloads", Kind::Folder, "downloads"},
    {"shell:personal", Kind::Folder, "documents"},
    {"shell:documents", Kind::Folder, "documents"},
    {"shell:my pictures", Kind::Folder, "pictures"},
    {"shell:pictures", Kind::Folder, "pictures"},
    {"shell:my music", Kind::Folder, "music"},
    {"shell:music", Kind::Folder, "music"},
    {"shell:my video", Kind::Folder, "videos"},
    {"shell:videos", Kind::Folder, "videos"},
    {"shell:profile", Kind::Folder, "home"},
    {"shell:startup", Kind::Folder, "autostart"},
    {"shell:fonts", Kind::Settings, "fonts"},
    {"shell:recyclebinfolder", Kind::Folder, "trash"},
    {"shell:controlpanelfolder", Kind::Settings, "home"},
    {"shell:appsfolder", Kind::Settings, "installedapps"},
};

// ms-settings: pages whose Windows name is not the Wild OS page id. The
// rest go to Settings as they are, which opens its home page for a name it
// does not know.
const std::pair<const char *, const char *> settingsPages[] = {
    {"", "home"},
    {"powersleep", "power"},
    {"batterysaver", "power"},
    {"storagesense", "storage"},
    {"connecteddevices", "devices"},
    {"mousetouchpad", "mouse"},
    {"devices-touchpad", "touchpad"},
    {"network-status", "network"},
    {"network-wifi", "network"},
    {"network-ethernet", "network"},
    {"network-vpn", "network"},
    {"network-proxy", "networkadvanced"},
    {"network-airplanemode", "network"},
    {"personalization", "personalisation"},
    {"personalization-background", "background"},
    {"personalization-colors", "colours"},
    {"colors", "colours"},
    {"lockscreen", "lockscreen"},
    {"appsfeatures", "installedapps"},
    {"appsforwebsites", "defaultapps"},
    {"startupapps", "startup"},
    {"yourinfo", "accounts"},
    {"emailandaccounts", "accounts"},
    {"signinoptions", "signin"},
    {"dateandtime", "datetime"},
    {"regionlanguage", "language"},
    {"gaming-gamebar", "gaming"},
    {"easeofaccess", "accessibility"},
    {"privacy", "privacy"},
    {"privacy-webcam", "camera"},
    {"privacy-microphone", "microphone"},
    {"privacy-location", "location"},
    {"windowsupdate", "update"},
    {"windowsupdate-history", "update"},
    {"windowsdefender", "privacy"},
    {"display-advanced", "display"},
    {"sound-devices", "sound"},
    {"apps-volume", "sound"},
    {"autoplay", "autoplay"},
    {"pen", "pen"},
};

QString settingsPage(const QString &windowsName)
{
    for (const auto &[from, to] : settingsPages) {
        if (windowsName == QLatin1String(from)) {
            return QString::fromLatin1(to);
        }
    }
    if (windowsName.startsWith(QLatin1String("easeofaccess"))) {
        return QStringLiteral("accessibility");
    }
    if (windowsName.startsWith(QLatin1String("privacy"))) {
        return QStringLiteral("privacy");
    }
    if (windowsName.startsWith(QLatin1String("windowsupdate"))) {
        return QStringLiteral("update");
    }
    return windowsName;
}

const Alias *findAlias(const QString &typed)
{
    QString name = typed.toLower();
    if (name.endsWith(QLatin1String(".exe"))) {
        name.chop(4);
    }
    for (const Alias &alias : aliases) {
        if (name == QLatin1String(alias.name)) {
            return &alias;
        }
    }
    return nullptr;
}

QString folderPath(const QString &name)
{
    if (name == QLatin1String("home")) {
        return QDir::homePath();
    }
    if (name == QLatin1String("autostart")) {
        return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/autostart");
    }
    const QHash<QString, QStandardPaths::StandardLocation> places = {
        {QStringLiteral("desktop"), QStandardPaths::DesktopLocation},
        {QStringLiteral("downloads"), QStandardPaths::DownloadLocation},
        {QStringLiteral("documents"), QStandardPaths::DocumentsLocation},
        {QStringLiteral("pictures"), QStandardPaths::PicturesLocation},
        {QStringLiteral("music"), QStandardPaths::MusicLocation},
        {QStringLiteral("videos"), QStandardPaths::MoviesLocation},
    };
    return QStandardPaths::writableLocation(places.value(name, QStandardPaths::HomeLocation));
}

// %TEMP%, %USERPROFILE% and the rest as Windows names them, then any
// variable of the session; ~ is the home folder.
QString expandVariables(const QString &text)
{
    static const QRegularExpression percent(QStringLiteral("%([A-Za-z_][A-Za-z0-9_]*)%"));
    const QString home = QDir::homePath();
    const QHash<QString, QString> windows = {
        {QStringLiteral("USERPROFILE"), home},
        {QStringLiteral("HOMEPATH"), home},
        {QStringLiteral("TEMP"), QDir::tempPath()},
        {QStringLiteral("TMP"), QDir::tempPath()},
        {QStringLiteral("APPDATA"), QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)},
        {QStringLiteral("LOCALAPPDATA"), QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)},
        {QStringLiteral("USERNAME"), qEnvironmentVariable("USER")},
        {QStringLiteral("COMPUTERNAME"), QSysInfo::machineHostName()},
    };
    QString out;
    qsizetype last = 0;
    auto it = percent.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        const QString name = match.captured(1).toUpper();
        QString value = windows.value(name);
        if (value.isEmpty()) {
            value = qEnvironmentVariable(match.captured(1).toLocal8Bit().constData());
        }
        out += text.mid(last, match.capturedStart() - last);
        out += value.isEmpty() ? match.captured(0) : value;
        last = match.capturedEnd();
    }
    out += text.mid(last);
    if (out == QLatin1String("~") || out.startsWith(QLatin1String("~/"))) {
        out = home + out.mid(1);
    }
    return out;
}

// A path as typed: from / or ~, or from the home folder with ./ and ../,
// which is where Run starts, as Windows starts it in the user's folder.
QString typedPath(const QString &text)
{
    if (text.startsWith(QLatin1Char('/'))) {
        return QDir::cleanPath(text);
    }
    if (text == QLatin1String(".") || text == QLatin1String("..") || text.startsWith(QLatin1String("./")) || text.startsWith(QLatin1String("../"))) {
        return QDir::cleanPath(QDir::homePath() + QLatin1Char('/') + text);
    }
    // A backslash alone is the top of the drive on Windows.
    if (text == QLatin1String("\\")) {
        return QStringLiteral("/");
    }
    return {};
}

// Installed with the system, rather than downloaded or made by the user:
// such a program typed in runs straight away, as a command would.
bool systemProgram(const QString &path)
{
    static const QStringList roots = {QStringLiteral("/usr/"), QStringLiteral("/opt/"), QStringLiteral("/bin/"), QStringLiteral("/sbin/")};
    const QString real = QFileInfo(path).canonicalFilePath();
    for (const QString &root : roots) {
        if (real.startsWith(root)) {
            return true;
        }
    }
    return false;
}

bool windowsProgram(const QMimeType &type)
{
    return type.inherits(QStringLiteral("application/x-ms-dos-executable")) || type.inherits(QStringLiteral("application/x-msi"))
        || type.inherits(QStringLiteral("application/x-msdownload")) || type.inherits(QStringLiteral("application/vnd.microsoft.portable-executable"));
}

// The program an app's Exec line starts, past env and its variables.
QString execProgram(const QString &exec)
{
    const QStringList words = KShell::splitArgs(exec);
    for (const QString &word : words) {
        if (word == QLatin1String("env") || (word.contains(QLatin1Char('=')) && !word.startsWith(QLatin1Char('/')))) {
            continue;
        }
        return word;
    }
    return {};
}

// The app in Start that starts this program in a window of its own, if
// any. One that opens in a terminal does not count: such a program runs in
// Terminal from here too. Nor does an app that is a script handed to an
// interpreter, or that would make python3 or bash count as windowed.
KService::Ptr windowedApp(const QString &program)
{
    static const QStringList interpreters = {
        QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("dash"), QStringLiteral("zsh"), QStringLiteral("python"),
        QStringLiteral("python3"), QStringLiteral("perl"), QStringLiteral("ruby"), QStringLiteral("node"), QStringLiteral("java"),
        QStringLiteral("flatpak"), QStringLiteral("wine"), QStringLiteral("env"), QStringLiteral("kstart"), QStringLiteral("pkexec"),
    };
    const QString name = QFileInfo(program).fileName();
    const QString real = QFileInfo(program).canonicalFilePath();
    const KService::List found = KApplicationTrader::query([&](const KService::Ptr &service) {
        if (service->terminal()) {
            return false;
        }
        const QString exec = execProgram(service->exec());
        if (exec.isEmpty() || interpreters.contains(QFileInfo(exec).fileName())) {
            return false;
        }
        if (QFileInfo(exec).fileName() == name) {
            return true;
        }
        const QString path = exec.startsWith(QLatin1Char('/')) ? exec : QStandardPaths::findExecutable(exec);
        return !path.isEmpty() && QFileInfo(path).canonicalFilePath() == real;
    });
    return found.isEmpty() ? KService::Ptr() : found.first();
}

// An app typed by its name in Start ("Files", "Store") or the last part
// of its id.
KService::Ptr appNamed(const QString &typed)
{
    const QString name = typed.toLower();
    const KService::List found = KApplicationTrader::query([&](const KService::Ptr &service) {
        return service->name().toLower() == name || service->desktopEntryName().section(QLatin1Char('.'), -1).toLower() == name;
    });
    return found.isEmpty() ? KService::Ptr() : found.first();
}

KJobUiDelegate *delegate()
{
    // The delegate still asks which app to use; only its error box, a
    // blocking one, is left out: the Run box says what went wrong.
    return KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingDisabled, nullptr);
}

// A program running as root draws on this session's screen: pkexec clears
// the environment, so where the screen is goes along by hand.
QStringList displayEnvironment()
{
    QStringList env;
    QString wayland = qEnvironmentVariable("WAYLAND_DISPLAY");
    if (!wayland.isEmpty()) {
        if (!wayland.startsWith(QLatin1Char('/'))) {
            wayland = qEnvironmentVariable("XDG_RUNTIME_DIR") + QLatin1Char('/') + wayland;
        }
        env << QStringLiteral("WAYLAND_DISPLAY=") + wayland;
    }
    for (const char *name : {"DISPLAY", "XAUTHORITY"}) {
        const QString value = qEnvironmentVariable(name);
        if (!value.isEmpty()) {
            env << QString::fromLatin1(name) + QLatin1Char('=') + value;
        }
    }
    return env;
}
}

RunApp::RunApp(QObject *parent)
    : QObject(parent)
{
    m_history = historyGroup().readEntry("Recent", QStringList());
}

void RunApp::setShown(bool shown)
{
    if (m_shown == shown) {
        return;
    }
    m_shown = shown;
    if (shown) {
        ++m_opened;
    }
    Q_EMIT shownChanged();
}

void RunApp::setBrowsing(bool browsing)
{
    if (m_browsing == browsing) {
        return;
    }
    m_browsing = browsing;
    Q_EMIT browsingChanged();
}

void RunApp::handle(const QStringList &arguments)
{
    if (arguments.contains(QStringLiteral("--daemon"))) {
        return;
    }
    if (m_browsing) {
        return;
    }
    setShown(!m_shown);
}

QString RunApp::run(const QString &input, bool admin)
{
    const QString text = input.trimmed();
    if (text.isEmpty()) {
        return {};
    }
    const QString error = start(text, expandVariables(text), admin);
    if (error.isEmpty()) {
        setShown(false);
    }
    return error;
}

QString RunApp::start(const QString &text, const QString &expanded, bool admin)
{
    const QString lower = expanded.toLower();
    if (const Alias *alias = findAlias(lower)) {
        switch (alias->kind) {
        case Kind::Settings:
            openSettings(text, QString::fromLatin1(alias->target));
            return {};
        case Kind::Folder:
            if (QLatin1String(alias->target) == QLatin1String("trash")) {
                openUrl(text, QUrl(QStringLiteral("trash:/")));
                return {};
            }
            return startPath(text, folderPath(QString::fromLatin1(alias->target)), {}, admin);
        default:
            break;
        }
    }
    if (lower.startsWith(QLatin1String("ms-settings:"))) {
        openSettings(text, settingsPage(lower.mid(12)));
        return {};
    }

    // A web address or another link that something on the system opens.
    static const QRegularExpression scheme(QStringLiteral("^([A-Za-z][A-Za-z0-9+.-]+):"));
    const QRegularExpressionMatch match = scheme.match(expanded);
    if (match.hasMatch() && !expanded.contains(QLatin1Char(' '))) {
        const QString name = match.captured(1).toLower();
        if (KProtocolInfo::isKnownProtocol(name) || KApplicationTrader::preferredService(QStringLiteral("x-scheme-handler/") + name)) {
            openUrl(text, QUrl::fromUserInput(expanded));
            return {};
        }
    }
    if (lower.startsWith(QLatin1String("www.")) && !expanded.contains(QLatin1Char(' '))) {
        openUrl(text, QUrl(QStringLiteral("https://") + expanded));
        return {};
    }

    // A path with spaces typed without quotes, as Windows takes it.
    const QString whole = typedPath(expanded);
    if (!whole.isEmpty() && QFileInfo::exists(whole)) {
        return startPath(text, whole, {}, admin);
    }

    KShell::Errors errors = KShell::NoError;
    const QStringList argv = KShell::splitArgs(expanded, KShell::AbortOnMeta, &errors);
    if (errors == KShell::FoundMeta) {
        startShellLine(text, expanded, admin);
        return {};
    }
    if (errors == KShell::BadQuoting || argv.isEmpty()) {
        return tr("Check the quotation marks in \"%1\", and then try again.").arg(text);
    }
    return startCommand(text, argv, admin);
}

QString RunApp::startCommand(const QString &text, const QStringList &argv, bool admin)
{
    const QString first = argv.first();
    const QStringList arguments = argv.mid(1);
    const QString notFound = tr("Wild OS can't find \"%1\". Make sure you typed the name correctly, and then try again.").arg(first);

    const QString path = typedPath(first);
    if (!path.isEmpty()) {
        if (!QFileInfo::exists(path)) {
            return notFound;
        }
        return startPath(text, path, arguments, admin);
    }

    if (const Alias *alias = findAlias(first)) {
        switch (alias->kind) {
        case Kind::Terminal:
            if (admin) {
                startShellLine(text, QString(), true);
            } else {
                startApp(text, QStringLiteral("org.wildos.terminal"), {}, false);
            }
            return {};
        case Kind::App:
            // explorer with a folder opens that folder.
            if (QLatin1String(alias->target) == QLatin1String("org.wildos.files") && !arguments.isEmpty()) {
                const QString folder = typedPath(expandVariables(arguments.first()));
                if (!folder.isEmpty()) {
                    return startPath(text, folder, {}, admin);
                }
            }
            if (KService::serviceByDesktopName(QString::fromLatin1(alias->target))) {
                startApp(text, QString::fromLatin1(alias->target), {}, false);
                return {};
            }
            break;
        case Kind::TextEditor:
            if (const KService::Ptr editor = KApplicationTrader::preferredService(QStringLiteral("text/plain"))) {
                startApp(text, editor->desktopEntryName(), arguments, false);
                return {};
            }
            break;
        case Kind::Calculator: {
            const KService::List found = KApplicationTrader::query([](const KService::Ptr &service) {
                return service->categories().contains(QStringLiteral("Calculator"));
            });
            if (!found.isEmpty()) {
                startApp(text, found.first()->desktopEntryName(), {}, false);
                return {};
            }
            break;
        }
        default:
            break;
        }
    }

    const QString program = QStandardPaths::findExecutable(first);
    if (!program.isEmpty()) {
        startProgram(text, program, arguments, admin, QString());
        return {};
    }
    if (arguments.isEmpty()) {
        if (const KService::Ptr app = appNamed(first)) {
            startApp(text, app->desktopEntryName(), {}, admin);
            return {};
        }
    }
    return notFound;
}

QString RunApp::startPath(const QString &text, const QString &path, const QStringList &arguments, bool admin)
{
    const QFileInfo info(path);
    if (!info.exists()) {
        return tr("Wild OS can't find \"%1\". Make sure you typed the name correctly, and then try again.").arg(path);
    }
    const QUrl url = QUrl::fromLocalFile(info.absoluteFilePath());
    if (info.isDir()) {
        if (admin) {
            QUrl elevated;
            elevated.setScheme(QStringLiteral("admin"));
            elevated.setPath(info.absoluteFilePath());
            startApp(text, QStringLiteral("org.wildos.files"), {elevated.toString()}, false);
        } else {
            openUrl(text, url);
        }
        return {};
    }

    const QMimeType type = QMimeDatabase().mimeTypeForFile(info);
    if (windowsProgram(type)) {
        if (const KService::Ptr runner = KApplicationTrader::preferredService(type.name())) {
            startApp(text, runner->desktopEntryName(), {info.absoluteFilePath()}, false);
            return {};
        }
    }
    if (info.isExecutable()) {
        if (systemProgram(path)) {
            startProgram(text, info.absoluteFilePath(), arguments, admin, QString());
            return {};
        }
        // A program or script from anywhere else asks first, as a double
        // click in Files does.
        if (KService::serviceByDesktopName(QStringLiteral("org.wildos.runfile"))) {
            auto job = new KIO::CommandLauncherJob(QStringLiteral("wildos-appbridge"), {QStringLiteral("--run"), info.absoluteFilePath()});
            job->setDesktopName(QStringLiteral("org.wildos.runfile"));
            watch(text, job);
            return {};
        }
    }
    if (admin) {
        QUrl elevated;
        elevated.setScheme(QStringLiteral("admin"));
        elevated.setPath(info.absoluteFilePath());
        openUrl(text, elevated);
    } else {
        openUrl(text, url);
    }
    return {};
}

void RunApp::startShellLine(const QString &text, const QString &line, bool admin)
{
    // Terminal stays open once the command has finished, so what it wrote
    // can be read; Enter closes it. As administrator with nothing to run
    // it is a root shell, as cmd run as administrator is.
    const QString bash = QStandardPaths::findExecutable(QStringLiteral("bash"));
    QStringList command;
    if (line.isEmpty()) {
        command = {QStringLiteral("pkexec"), QStringLiteral("--keep-cwd"), bash, QStringLiteral("-l")};
    } else {
        const QString runner = admin ? QStringLiteral("pkexec --keep-cwd \"$0\" -c \"$1\"") : QStringLiteral("\"$0\" -c \"$1\"");
        command = {bash, QStringLiteral("-c"), runner + QStringLiteral("; printf '\\n%s ' \"$2\"; read -r _"), bash, line, tr("Press Enter to close.")};
    }
    const QString terminal = QStandardPaths::findExecutable(QStringLiteral("wildos-terminal"));
    KIO::CommandLauncherJob *job;
    if (!terminal.isEmpty()) {
        job = new KIO::CommandLauncherJob(terminal, QStringList{QStringLiteral("--workdir"), QDir::homePath(), QStringLiteral("-e")} + command);
        job->setDesktopName(QStringLiteral("org.wildos.terminal"));
    } else {
        job = new KIO::CommandLauncherJob(QStringLiteral("x-terminal-emulator"), QStringList{QStringLiteral("-e")} + command);
    }
    job->setWorkingDirectory(QDir::homePath());
    watch(text, job);
}

void RunApp::startProgram(const QString &text, const QString &program, const QStringList &arguments, bool admin, const QString &desktopName)
{
    const KService::Ptr app = windowedApp(program);
    if (!app) {
        startShellLine(text, KShell::joinArgs(QStringList{program} + arguments), admin);
        return;
    }
    KIO::CommandLauncherJob *job;
    if (admin) {
        job = new KIO::CommandLauncherJob(QStringLiteral("pkexec"), QStringList{QStringLiteral("env")} + displayEnvironment() + QStringList{program} + arguments);
    } else {
        job = new KIO::CommandLauncherJob(program, arguments);
        job->setDesktopName(desktopName.isEmpty() ? app->desktopEntryName() : desktopName);
    }
    job->setWorkingDirectory(QDir::homePath());
    watch(text, job);
}

void RunApp::startApp(const QString &text, const QString &desktopId, const QStringList &arguments, bool admin)
{
    const KService::Ptr service = KService::serviceByDesktopName(desktopId);
    if (!service) {
        return;
    }
    if (admin) {
        const QString program = QStandardPaths::findExecutable(execProgram(service->exec()));
        if (!program.isEmpty()) {
            startProgram(text, program, arguments, true, desktopId);
            return;
        }
    }
    auto *job = new KIO::ApplicationLauncherJob(service);
    QList<QUrl> urls;
    for (const QString &argument : arguments) {
        urls << QUrl::fromUserInput(argument, QDir::homePath(), QUrl::AssumeLocalFile);
    }
    job->setUrls(urls);
    watch(text, job);
}

void RunApp::openUrl(const QString &text, const QUrl &url)
{
    auto *job = new KIO::OpenUrlJob(url);
    job->setRunExecutables(false);
    watch(text, job);
}

void RunApp::openSettings(const QString &text, const QString &page)
{
    auto *job = new KIO::CommandLauncherJob(QStringLiteral("wildos-settings"), {QStringLiteral("--page"), page});
    job->setDesktopName(QStringLiteral("org.wildos.settings"));
    watch(text, job);
}

void RunApp::watch(const QString &text, KJob *job)
{
    job->setUiDelegate(delegate());
    connect(job, &KJob::result, this, [this, text](KJob *job) {
        if (!job->error()) {
            remember(text);
            return;
        }
        if (job->error() == KJob::KilledJobError || job->error() == KIO::ERR_USER_CANCELED) {
            return;
        }
        setShown(true);
        Q_EMIT failed(text, job->errorString());
    });
    job->start();
}

void RunApp::remember(const QString &text)
{
    m_history.removeAll(text);
    m_history.prepend(text);
    while (m_history.size() > historySize) {
        m_history.removeLast();
    }
    KConfigGroup group = historyGroup();
    group.writeEntry("Recent", m_history);
    group.sync();
    Q_EMIT historyChanged();
}

void RunApp::forget(const QString &entry)
{
    if (!m_history.removeAll(entry)) {
        return;
    }
    KConfigGroup group = historyGroup();
    group.writeEntry("Recent", m_history);
    group.sync();
    Q_EMIT historyChanged();
}

QStringList RunApp::complete(const QString &input) const
{
    constexpr int most = 8;
    QStringList out;
    if (input.isEmpty()) {
        return out;
    }
    for (const QString &entry : m_history) {
        if (entry.startsWith(input, Qt::CaseInsensitive) && entry != input) {
            out << entry;
        }
    }
    // Files and folders, once what is typed is a path.
    const QString expanded = expandVariables(input);
    const QString path = typedPath(expanded);
    if (path.isEmpty() || out.size() >= most) {
        return out.mid(0, most);
    }
    const qsizetype slash = expanded.lastIndexOf(QLatin1Char('/'));
    if (slash < 0) {
        return out.mid(0, most);
    }
    const QString folder = typedPath(expanded.left(slash + 1));
    const QString start = expanded.mid(slash + 1);
    QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot;
    if (start.startsWith(QLatin1Char('.'))) {
        filters |= QDir::Hidden;
    }
    const QFileInfoList entries = QDir(folder).entryInfoList(filters, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    const QString typedFolder = input.left(input.lastIndexOf(QLatin1Char('/')) + 1);
    for (const QFileInfo &entry : entries) {
        if (!entry.fileName().startsWith(start, Qt::CaseInsensitive)) {
            continue;
        }
        const QString suggestion = typedFolder + entry.fileName() + (entry.isDir() ? QStringLiteral("/") : QString());
        if (!out.contains(suggestion) && suggestion != input) {
            out << suggestion;
        }
        if (out.size() >= most) {
            break;
        }
    }
    return out;
}

QString RunApp::quotedPath(const QUrl &url) const
{
    const QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
    return path.contains(QLatin1Char(' ')) ? QLatin1Char('"') + path + QLatin1Char('"') : path;
}

QUrl RunApp::homeUrl() const
{
    return QUrl::fromLocalFile(QDir::homePath());
}
