#ifndef STICKERPICKER_H
#define STICKERPICKER_H

#include <bb/cascades/DataModel>
#include <bb/cascades/Image>
#include <bb/cascades/ImageView>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class EngineLink;
class StickerModel;

// The sticker page's data: Favourites and Recent, the two groups of a grid, from one stickers.get each time
// a page opens. A picture is asked, downloaded and decoded only when the grid shows its cell, at most four at
// a time, decoding on a worker thread. One for each page: what it holds goes with the page, the pictures
// stay as files in data/cache/previews.
class StickerPicker : public QObject
{
    Q_OBJECT
public:
    StickerPicker(EngineLink *engine, QObject *parent);

    // The groups are the top level (itemType "header", data the title), their stickers the children
    // (itemType "item", data {hash, image, hasImage, fave}). image is an empty Image until the picture is ready.
    bb::cascades::DataModel *model() const;
    bool loading() const { return m_loading; }
    bool empty() const { return m_groups.isEmpty(); }

    void load();
    void fave(const QString &hash, bool on);
    // Shows the sticker's own file in imageView at side px; the view already has its grid picture.
    void preview(QObject *imageView, const QString &hash, int side);
    void endPreview();

signals:
    void stateChanged();

private slots:
    void onReplied(const QString &id, const QString &cmd, const QVariant &result);
    void onFailed(const QString &id);
    void onDecoded();

private:
    friend class StickerModel;

    struct Group {
        QString title;
        QStringList hashes;
    };

    void setLists(const QVariantMap &lists);
    void addGroup(QList<Group> *groups, const QVariantList &stickers, const QString &title);
    void ask(const QString &hash);
    void pump();
    void decode(const QString &hash, const QString &path, int side);

    QVariant rowData(const QVariantList &indexPath);

    QPointer<EngineLink> m_engine;
    StickerModel *m_model;
    QList<Group> m_groups; // what the grid shows, never an empty one
    QSet<QString> m_faves;
    QHash<QString, QString> m_path; // hash -> the sticker's file, "" until stickers.file brings it
    bool m_loading;
    QString m_idGet;
    QSet<QString> m_faveIds;
    QHash<QString, bb::cascades::Image> m_images;
    QSet<QString> m_asked;
    QStringList m_queue;             // the last asked goes first: it is the one on screen
    QHash<QString, QString> m_files;
    int m_decoding;
    QPointer<bb::cascades::ImageView> m_previewView;
    QString m_previewId;
    QString m_previewHash;
    int m_previewSide;
    int m_previewTok; // a decode or an answer for an earlier preview is dropped
};

#endif
