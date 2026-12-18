// From the repo root, on a host with Qt 6:
// c++ -std=c++17 -pthread app/tests/media_preview_test.cpp app/src/MediaPreview.cpp $(pkg-config --cflags --libs Qt6Core Qt6Gui) -o /tmp/media_preview_test && /tmp/media_preview_test

#include "../src/MediaPreview.h"
#include "../src/Sticker.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QTemporaryDir>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <future>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::fprintf(stderr, "Line %d: %s\n", __LINE__, #condition); \
        std::abort(); \
    } \
} while (false)

using MediaPreview::Result;
using MediaPreview::Source;

static std::atomic<int> stickerDecodes{0};

QImage Sticker::still(const QString &, int side)
{
    ++stickerDecodes;
    QImage image(side, side, QImage::Format_ARGB32);
    image.fill(Qt::magenta);
    return image;
}

bool Sticker::animated(const QString &)
{
    return true;
}

static QSharedPointer<Source> photo(const QString &path)
{
    return QSharedPointer<Source>(new Source{"chat", "../shared-id", path, {}, 1, false, 0});
}

static void writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    CHECK(file.write(bytes) == bytes.size());
}

static QByteArray thumbnail()
{
    QImage image(20, 20, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    CHECK(buffer.open(QIODevice::WriteOnly));
    CHECK(image.save(&buffer, "PNG"));
    return bytes;
}

static void checkEmpty(const Result &result)
{
    CHECK(result.file.isEmpty());
    CHECK(result.bytes.isEmpty());
    CHECK(result.dimensions.isEmpty());
    CHECK(!result.animated);
}

static void checkBlur(const Result &result, bool square, bool red)
{
    CHECK(result.file.isEmpty());
    CHECK(!result.animated);
    CHECK(result.bytes.startsWith(QByteArray::fromHex("ffd8")));
    const QImage image = QImage::fromData(result.bytes, "JPEG");
    CHECK(image.width() == 160);
    CHECK(square ? image.height() == 160 : image.height() >= 50 && image.height() <= 70);
    const QColor center = image.pixelColor(image.width() / 2, image.height() / 2);
    CHECK(red ? center.red() > 200 && center.blue() < 30
              : center.blue() > 200 && center.red() < 30);
}

int main(int argc, char **argv)
{
    QTemporaryDir home;
    CHECK(home.isValid());
    CHECK(qputenv("HOME", QFile::encodeName(home.path())));
    QCoreApplication app(argc, argv);
    CHECK(QDir::homePath() == home.path());

    const QDir cache(home.filePath("cache/previews"));
    const QString path = home.filePath("photo.jpg");
    const QString missing = home.filePath("missing.jpg");
    const QString corrupt = home.filePath("corrupt.jpg");
    const QString unreadable = home.filePath("unreadable.jpg");
    QImage original(2400, 1000, QImage::Format_RGB32);
    original.fill(Qt::red);
    CHECK(original.save(path, "JPEG", 90));
    writeFile(corrupt, "broken image");
    CHECK(QFile::copy(path, unreadable));
    CHECK(QFile::setPermissions(unreadable, QFileDevice::WriteOwner));

    auto covered = photo(path);
    covered->covered = true;
    covered->thumb = thumbnail();
    checkBlur(MediaPreview::make(covered), false, true);
    covered->path = missing;
    checkBlur(MediaPreview::make(covered), true, false);
    covered->path = corrupt;
    checkBlur(MediaPreview::make(covered), true, false);
    if (!QFileInfo(unreadable).isReadable()) {
        covered->path = unreadable;
        checkBlur(MediaPreview::make(covered), true, false);
        checkEmpty(MediaPreview::make(photo(unreadable)));
    }
    covered->path = corrupt;
    covered->thumb.clear();
    checkEmpty(MediaPreview::make(covered));
    covered->thumb = thumbnail();
    covered->kind = 2;
    covered->path = path;
    checkBlur(MediaPreview::make(covered), true, false);
    covered->thumb.clear();
    checkEmpty(MediaPreview::make(covered));
    CHECK(cache.entryList(QDir::Files | QDir::Hidden).isEmpty());

    auto source = photo(path);
    const Result first = MediaPreview::make(source);
    CHECK(first.file.startsWith(cache.absolutePath() + '/'));
    CHECK(first.bytes.isEmpty());
    CHECK(first.dimensions == QSize(2400, 1000));
    CHECK(QImage(first.file, "JPEG").size() == QSize(1280, 533));
    CHECK(MediaPreview::make(source).file == first.file);

    auto otherChat = photo(path);
    otherChat->chat = "other-chat";
    const Result other = MediaPreview::make(otherChat);
    CHECK(!other.file.isEmpty() && other.file != first.file);

    CHECK(QFile::remove(first.file));
    CHECK(MediaPreview::make(source).file == first.file);
    CHECK(QImage(first.file, "JPEG").size() == QSize(1280, 533));

    QFile originalFile(path);
    CHECK(originalFile.open(QIODevice::ReadWrite));
    const QDateTime modified = originalFile.fileTime(QFileDevice::FileModificationTime);
    CHECK(originalFile.setFileTime(modified.addSecs(10), QFileDevice::FileModificationTime));
    originalFile.close();
    const Result revised = MediaPreview::make(source);
    CHECK(!revised.file.isEmpty() && revised.file != first.file);
    CHECK(revised.dimensions == first.dimensions);
    CHECK(QImage(revised.file, "JPEG").size() == QSize(1280, 533));

    QImage portrait(900, 1000, QImage::Format_RGB32);
    portrait.fill(Qt::green);
    CHECK(portrait.save(path, "JPEG", 90));
    const Result portraitResult = MediaPreview::make(source);
    CHECK(portraitResult.dimensions == QSize(900, 1000));
    CHECK(QImage(portraitResult.file, "JPEG").size() == QSize(640, 711));

    checkEmpty(MediaPreview::make(photo(missing)));
    checkEmpty(MediaPreview::make(photo(corrupt)));
    QWeakPointer<Source> expired = photo(path);
    CHECK(expired.isNull());
    checkEmpty(MediaPreview::make(expired));

    auto sticker = photo(corrupt);
    sticker->kind = 5;
    const Result stickerResult = MediaPreview::make(sticker);
    CHECK(stickerResult.file.isEmpty());
    CHECK(QImage::fromData(stickerResult.bytes, "PNG").size() == QSize(180, 180));
    CHECK(stickerResult.animated);
    CHECK(MediaPreview::make(sticker).bytes == stickerResult.bytes);
    CHECK(stickerDecodes == 1);

    auto duplicate = photo(path);
    duplicate->id = "concurrent";
    std::promise<void> start;
    const auto ready = start.get_future().share();
    const auto request = duplicate.toWeakRef();
    auto make = [ready, request]() {
        ready.wait();
        return MediaPreview::make(request);
    };
    auto left = std::async(std::launch::async, make);
    auto right = std::async(std::launch::async, make);
    const int cacheCount = cache.entryList(QDir::Files | QDir::Hidden).size();
    start.set_value();
    const Result one = left.get();
    const Result two = right.get();
    CHECK(!one.file.isEmpty() && one.file == two.file);
    CHECK(QImage(one.file, "JPEG").size() == QSize(640, 711));
    CHECK(cache.entryList(QDir::Files | QDir::Hidden).size() == cacheCount + 1);

    std::puts("media preview tests passed");
}
