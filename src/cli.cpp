#include "cli.h"

#include "searchquery.h"
#include "noteindex.h"
#include "workspace.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QUrl>

QString Cli::usage() {
    return QStringLiteral(
        "Usage: corvus [FILE]\n"
        "       corvus notes list [--json]\n"
        "       corvus notes search <query> [--case] [--json]\n"
        "       corvus notes backlinks <file> [--unlinked] [--json]\n"
        "\n"
        "Opens FILE, a Markdown file, or an empty document without one. Corvus\n"
        "is a graphical app and keeps running until its window is closed.\n"
        "\n"
        "Options:\n"
        "  -h, --help     Show this message and exit\n"
        "  -v, --version  Show the version and exit\n");
}

std::optional<int> Cli::handleArguments(const QStringList &arguments, const QString &version) {
    if (arguments.size() < 2)
        return std::nullopt;

    const QString &first = arguments.at(1);
    if (first == "notes") {
        QTextStream out(stdout), err(stderr);
        return runNotes(arguments.mid(2), out, err);
    }
    if (first == QLatin1String("-h") || first == QLatin1String("--help")) {
        QTextStream(stdout) << usage();
        return 0;
    }
    if (first == QLatin1String("-v") || first == QLatin1String("--version")) {
        QTextStream(stdout) << QStringLiteral("corvus %1\n").arg(version);
        return 0;
    }

    return std::nullopt;
}

std::optional<int> Cli::handleArguments(int argc, char *argv[], const QString &version) {
    QStringList arguments;
    arguments.reserve(argc);
    for (int index = 0; index < argc; ++index)
        arguments.append(QString::fromLocal8Bit(argv[index]));

    if (arguments.value(1) == "notes" && !QCoreApplication::instance()) {
        QCoreApplication app(argc, argv);
        app.setOrganizationName("Corvus");
        app.setApplicationName("corvus");
        return handleArguments(arguments, version);
    }
    return handleArguments(arguments, version);
}

int Cli::runNotes(QStringList arguments, QTextStream &out, QTextStream &err) {
    const bool json = arguments.removeAll("--json") > 0;
    const auto fail = [&](const QString &message) {
        err << message << '\n';
        return 1;
    };
    const QString command = arguments.value(0);
    const bool sensitive = command == "search" && arguments.removeAll("--case") > 0;
    const bool mentions = command == "backlinks" && arguments.removeAll("--unlinked") > 0;
    const QString value = arguments.value(1);
    if (!(command == "list" && arguments.size() == 1) &&
        !((command == "search" || command == "backlinks") && arguments.size() == 2 &&
          !value.trimmed().isEmpty()))
        return fail(usage());

    NoteIndex index;
    index.root = Workspace::configuredFolder().toLocalFile();
    if (index.root.isEmpty() || !QFileInfo(index.root).isDir())
        return fail("Choose a notes folder in Corvus first.");
    index.update();
    if (!index.error.isEmpty())
        return fail(index.error);
    const QString target = command == "backlinks" ? index.resolve(value) : QString();
    if (command == "backlinks" && target.isEmpty())
        return fail("Note not found: " + value);
    NoteIndex::Rows results;
    if (command == "search") {
        const SearchQuery query(value, sensitive);
        if (!query.error().isEmpty())
            return fail(query.error());
        results = query.search(index);
    } else if (command == "backlinks") {
        results = mentions ? index.mentions(target) : index.inbound(target);
    } else {
        for (const auto &note : std::as_const(index.notes))
            results.append(note.row());
    }
    QJsonArray rows;
    for (auto &row : results) {
        if (json) {
            row.remove("pinned");
            rows.append(QJsonObject::fromVariantMap(row));
        } else {
            out << row.value("relativePath").toString() << '\t' << row.value("title").toString();
            if (command != "list")
                out << '\t' << row.value("matchCount").toInt();
            out << '\n';
            const auto matches = row.value("matches").toList();
            for (const auto &match : matches) {
                const auto hit = match.toMap();
                out << "  " << hit.value("line").toInt() + 1 << ':' << hit.value("context").toString() << '\n';
            }
        }
    }
    if (json)
        out << QString::fromUtf8(QJsonDocument(rows).toJson(QJsonDocument::Compact)) << '\n';
    return 0;
}
