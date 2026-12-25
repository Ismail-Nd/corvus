#include "linkpreview.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QUrl>

namespace {
constexpr qint64 maxBytes = 512 * 1024;

QString plain(const QString &html) {
    return QTextDocumentFragment::fromHtml(html).toPlainText().simplified();
}

QString attribute(const QString &tag, const QString &name) {
    const QRegularExpression re(QStringLiteral(R"re(\b%1\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))re").arg(name),
                                QRegularExpression::CaseInsensitiveOption);
    const auto match = re.match(tag);
    if (!match.hasMatch()) return {};
    for (int i = 1; i <= 3; ++i)
        if (match.capturedStart(i) >= 0) return plain(match.captured(i));
    return {};
}
}

LinkPreview::LinkPreview(QObject *parent) : QObject(parent) {}

QVariantMap LinkPreview::parse(const QByteArray &bytes, const QString &base) {
    // The head is where the card lives; the body can be megabytes of script.
    QByteArray head = bytes;
    const int bodyAt = head.indexOf("<body");
    if (bodyAt > 0) head.truncate(bodyAt);
    QString html;
    const QRegularExpression charsetRe(QStringLiteral(R"(charset\s*=\s*["']?([\w-]+))"), QRegularExpression::CaseInsensitiveOption);
    const auto charset = charsetRe.match(QString::fromLatin1(head.left(4096)));
    if (charset.hasMatch()) {
        QStringDecoder decoder(charset.captured(1).toUtf8().constData());
        html = decoder.isValid() ? decoder.decode(head) : QString::fromUtf8(head);
    } else {
        html = QString::fromUtf8(head);
    }

    QVariantMap meta;
    static const QRegularExpression metaRe(QStringLiteral(R"(<meta\b[^>]*>)"), QRegularExpression::CaseInsensitiveOption);
    auto metas = metaRe.globalMatch(html);
    while (metas.hasNext()) {
        const QString tag = metas.next().captured();
        QString key = attribute(tag, QStringLiteral("property"));
        if (key.isEmpty()) key = attribute(tag, QStringLiteral("name"));
        const QString content = attribute(tag, QStringLiteral("content"));
        key = key.toLower();
        if (!key.isEmpty() && !content.isEmpty() && !meta.contains(key)) meta.insert(key, content);
    }
    const QUrl baseUrl(base);
    const auto absolute = [&](const QString &link) {
        return link.isEmpty() ? QString() : baseUrl.resolved(QUrl(link)).toString();
    };
    const auto first = [&](std::initializer_list<const char *> keys) {
        for (const char *key : keys)
            if (const auto value = meta.value(QLatin1String(key)).toString(); !value.isEmpty()) return value;
        return QString();
    };

    QVariantMap card;
    QString title = first({"og:title", "twitter:title"});
    if (title.isEmpty()) {
        static const QRegularExpression titleRe(QStringLiteral(R"(<title[^>]*>([\s\S]*?)</title>)"), QRegularExpression::CaseInsensitiveOption);
        title = plain(titleRe.match(html).captured(1));
    }
    card.insert("title", title.left(300));
    card.insert("description", first({"og:description", "twitter:description", "description"}).left(400));
    QString site = first({"og:site_name", "application-name"});
    if (site.isEmpty()) site = baseUrl.host().remove(QRegularExpression(QStringLiteral("^www\\.")));
    card.insert("site", site);
    const QString image = absolute(first({"og:image", "og:image:url", "twitter:image", "twitter:image:src"}));
    card.insert("image", image.startsWith(QLatin1String("http")) ? image : QString());

    QString icon;
    static const QRegularExpression linkRe(QStringLiteral(R"(<link\b[^>]*>)"), QRegularExpression::CaseInsensitiveOption);
    auto links = linkRe.globalMatch(html);
    while (links.hasNext() && icon.isEmpty()) {
        const QString tag = links.next().captured();
        const QString rel = attribute(tag, QStringLiteral("rel")).toLower();
        if (rel.split(' ').contains(QLatin1String("icon")) || rel == QLatin1String("apple-touch-icon"))
            icon = absolute(attribute(tag, QStringLiteral("href")));
    }
    if (icon.isEmpty() && baseUrl.isValid()) icon = baseUrl.resolved(QUrl(QStringLiteral("/favicon.ico"))).toString();
    card.insert("icon", icon.startsWith(QLatin1String("http")) ? icon : QString());
    return card;
}

QVariantMap LinkPreview::lookup(const QString &url) {
    const QUrl parsed(url);
    if (!parsed.isValid() || (parsed.scheme() != QLatin1String("http") && parsed.scheme() != QLatin1String("https")))
        return {{"state", "failed"}, {"url", url}};
    if (const auto it = m_cache.constFind(url); it != m_cache.constEnd())
        return *it;
    QVariantMap loading{{"state", "loading"}, {"url", url}, {"site", parsed.host()}};
    m_cache.insert(url, loading);
    fetch(url);
    return loading;
}

void LinkPreview::fetch(const QString &url) {
    if (!m_network) {
        m_network = new QNetworkAccessManager(this);
        m_network->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    }
    QNetworkRequest request{QUrl(url)};
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) Corvus link preview"));
    request.setRawHeader("Accept", "text/html,application/xhtml+xml;q=0.9,*/*;q=0.1");
    request.setMaximumRedirectsAllowed(5);
    request.setTransferTimeout(8000);
    QNetworkReply *reply = m_network->get(request);
    auto *buffer = new QByteArray;
    const auto finish = [this, reply, buffer, url](bool aborted) {
        QVariantMap card{{"url", url}};
        const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
        if ((reply->error() == QNetworkReply::NoError || aborted) && !buffer->isEmpty()
                && (type.isEmpty() || type.contains(QLatin1String("html")))) {
            card.insert(parse(*buffer, reply->url().toString()));
            card.insert("state", "ready");
        } else if (reply->error() == QNetworkReply::NoError && type.startsWith(QLatin1String("image/"))) {
            card.insert({{"state", "ready"}, {"image", url}, {"site", QUrl(url).host()}, {"title", QUrl(url).fileName()}});
        } else {
            card.insert({{"state", "failed"}, {"site", QUrl(url).host()}});
        }
        delete buffer;
        m_cache.insert(url, card);
        emit updated(url);
        reply->deleteLater();
    };
    connect(reply, &QNetworkReply::readyRead, this, [reply, buffer, finish] {
        buffer->append(reply->read(maxBytes - buffer->size()));
        // The head has been read, or enough of the page to give up on it.
        if (buffer->size() >= maxBytes || buffer->contains("<body") || buffer->contains("<BODY")) {
            QObject::disconnect(reply, nullptr, nullptr, nullptr);
            reply->abort();
            finish(true);
        }
    });
    connect(reply, &QNetworkReply::finished, this, [reply, buffer, finish] {
        buffer->append(reply->readAll().left(maxBytes - buffer->size()));
        finish(false);
    });
}
