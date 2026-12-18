#include <QColor>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QProcess>
#include <QSocketNotifier>
#include <QTimer>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <QWebEngineUrlRequestInterceptor>
#include <unistd.h>

class LocalOnly : public QWebEngineUrlRequestInterceptor {
    void interceptRequest(QWebEngineUrlRequestInfo &request) override {
        if (request.requestUrl().scheme() != "qrc") request.block(true);
    }
};

// One off-the-record page. The editor owns the queue, deadline and idle timeout.
// Only our own page is loaded. Snippets cross the boundary as JSON data.
class Worker : public QObject {
    LocalOnly filter;
    QWebEngineProfile profile;
    QWebEnginePage page{&profile};
    QSocketNotifier input{STDIN_FILENO, QSocketNotifier::Read};
    QByteArray buffer;

    void reply(QJsonObject object) {
        auto data = QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
        fwrite(data.constData(), 1, data.size(), stdout);
        fflush(stdout);
        input.setEnabled(true);
    }

    void poll() {
        page.runJavaScript("result", [this](const QVariant &value) {
            if (QCoreApplication::closingDown()) return;
            if (value.isNull()) {
                QTimer::singleShot(15, this, &Worker::poll);
                return;
            }
            auto result = QJsonObject::fromVariantMap(value.toMap());
            if (result.contains("error")) return reply(result);
            const QSize size(result["width"].toInt(), result["height"].toInt());
            if (size.isEmpty() || size.width() > 8192 || size.height() > 8192)
                return reply({});
            QPageSize paper(QSizeF(size) * .75, QPageSize::Point, {}, QPageSize::ExactMatch);
            // Printing outlines KaTeX web fonts and flattens Mermaid's CSS,
            // HTML labels and markers into geometry supported by Qt SVG.
            page.printToPdf([this, result](const QByteArray &pdf) mutable {
                if (pdf.isEmpty()) return reply({});
                QProcess convert;
                convert.start("pdftocairo", {"-svg", "-f", "1", "-l", "1", "-", "-"});
                convert.write(pdf);
                convert.closeWriteChannel();
                if (!convert.waitForFinished(5000) || convert.exitCode()) return reply({});
                auto svg = convert.readAllStandardOutput();
                if (!svg.contains("<svg") || svg.size() > 8000000) return reply({});
                result["svg"] = QString::fromUtf8(svg);
                reply(result);
            }, QPageLayout(paper, QPageLayout::Portrait, {}));
        });
    }

public:
    Worker() {
        input.setEnabled(false);
        profile.setUrlRequestInterceptor(&filter);
        page.settings()->setAttribute(QWebEngineSettings::JavascriptCanOpenWindows, false);
        page.settings()->setAttribute(QWebEngineSettings::LocalContentCanAccessFileUrls, false);
        page.setBackgroundColor(Qt::transparent);
        connect(&page, &QWebEnginePage::loadFinished, this, [this](bool ok) {
            if (!ok) QCoreApplication::exit(1);
            else input.setEnabled(true);
        });
        connect(&input, &QSocketNotifier::activated, this, [this] {
            char chunk[8192];
            auto count = read(STDIN_FILENO, chunk, sizeof(chunk));
            if (count <= 0) return QCoreApplication::quit();
            buffer.append(chunk, count);
            if (!buffer.endsWith('\n')) return;
            input.setEnabled(false);
            const auto request = QJsonDocument::fromJson(buffer);
            buffer.clear();
            if (!request.isObject()) return reply({});
            page.runJavaScript("draw(" + QString::fromUtf8(request.toJson(QJsonDocument::Compact)) + ")");
            poll();
        });
        page.load(QUrl("qrc:/render/index.html"));
    }
};

int main(int argc, char **argv) {
    QGuiApplication application(argc, argv);
    Worker worker;
    return application.exec();
}
