#pragma once

#include <QObject>
#include <QVariantMap>
#include <QUrl>

class QImage;
struct NoteIndex;

// Shared by the reader and the page preview. Keep navigation and folding
// outside the HTML so only links issued by the renderer can perform actions.
class MarkdownRenderer : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE QVariantMap render(QObject *library, const QUrl &url, const QString &source,
                                   const QVariantMap &options) const;
    Q_INVOKABLE QVariantMap preview(QObject *library, const QString &path, int position) const;
    Q_INVOKABLE QVariantList decorations(QObject *document) const;
    Q_INVOKABLE int anchorPosition(QObject *document, const QString &name) const;

    Q_INVOKABLE QString pasteImage(const QString &root, const QString &folder);
    Q_INVOKABLE QString dropImage(const QString &root, const QString &folder, const QUrl &url);
    // Copies a file into the attachments folder under its own name and
    // returns the embed for a picture, or a [[link]] for anything else. A file
    // already in the vault is embedded or linked where it is.
    Q_INVOKABLE QString importFile(const QString &root, const QString &folder, const QUrl &url);
    Q_INVOKABLE QString dropData(const QString &root, const QString &folder, const QByteArray &data);
    // Where an attachment named in a note lives: beside the note, at the top
    // of the vault, in the attachments folder, or anywhere in the vault by
    // its file name, as Obsidian finds it. Empty when it is not in the vault.
    static QString findAttachment(const QString &root, const QString &noteDir,
                                  const QString &folder, const QString &name);
    // {path, url, picture, width, height} for a file a note links to, or {}.
    Q_INVOKABLE QVariantMap resolveFile(QObject *library, const QUrl &note, const QString &target,
                                        const QString &folder = QStringLiteral("attachments")) const;
    QVariantMap renderNote(const NoteIndex &index, const QString &path, const QString &source,
                           const QVariantMap &options = {}) const;
signals:
    void attachmentError();

private:
    QString saveImage(const QString &root, const QString &folder, const QImage &image);
    bool attachmentsDir(const QString &root, const QString &folder, class QDir &dir) const;
};
