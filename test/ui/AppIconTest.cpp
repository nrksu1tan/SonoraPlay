#include <gtest/gtest.h>

#include "ui/AppIcon.h"

#include <QDir>
#include <QFile>
#include <QPainter>
#include <QTemporaryDir>
#include <QtEndian>

namespace
{
    const QList<int> IcoSizes = { 16, 20, 24, 32, 40, 48, 64, 128, 256 };

    quint16 Read16(const QByteArray& data, int offset)
    {
        return qFromLittleEndian<quint16>(data.constData() + offset);
    }

    quint32 Read32(const QByteArray& data, int offset)
    {
        return qFromLittleEndian<quint32>(data.constData() + offset);
    }
}

TEST(AppIcon, RendersEverySize)
{
    for (const int size : IcoSizes)
    {
        const QImage image = ui::AppIcon::Render(size);
        ASSERT_FALSE(image.isNull()) << size;
        EXPECT_EQ(image.width(), size);
        EXPECT_EQ(image.height(), size);
    }
}

TEST(AppIcon, RoundWithTransparentCorners)
{
    for (const int size : IcoSizes)
    {
        const QImage image = ui::AppIcon::Render(size);
        EXPECT_EQ(qAlpha(image.pixel(0, 0)), 0) << size;
        EXPECT_EQ(qAlpha(image.pixel(size - 1, 0)), 0) << size;
        EXPECT_EQ(qAlpha(image.pixel(0, size - 1)), 0) << size;
        EXPECT_EQ(qAlpha(image.pixel(size - 1, size - 1)), 0) << size;
    }
}

TEST(AppIcon, OpaqueRecord)
{
    for (const int size : IcoSizes)
    {
        const QImage image = ui::AppIcon::Render(size);
        // between the label and the rim: the black vinyl
        const QRgb vinyl = image.pixel(size / 2, size / 2 - static_cast<int>(size * 0.36));
        EXPECT_EQ(qAlpha(vinyl), 255) << size;
        EXPECT_LT(qGray(vinyl), 110) << size;
    }
}

TEST(AppIcon, SunsetLabelIsWarm)
{
    const QImage image = ui::AppIcon::Render(256);
    // the upper part of the label: the yellow-orange sun
    const QColor sun = image.pixelColor(128, 128 - 28);
    EXPECT_GT(sun.red(), 200);
    EXPECT_GT(sun.red(), sun.blue() + 80);
}

TEST(AppIcon, PlaceholderArtIsRound)
{
    const QImage art = ui::AppIcon::PlaceholderArt(120);
    ASSERT_EQ(art.size(), QSize(120, 120));
    EXPECT_EQ(qAlpha(art.pixel(0, 0)), 0);
    EXPECT_EQ(qAlpha(art.pixel(60, 60 - 30)), 255);
}

TEST(AppIcon, PaintLabelStaysInItsCircle)
{
    QImage image(100, 100, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        ui::AppIcon::PaintLabel(painter, QRectF(25, 25, 50, 50));
    }
    EXPECT_EQ(qAlpha(image.pixel(10, 10)), 0);
    EXPECT_EQ(qAlpha(image.pixel(90, 50)), 0);
    EXPECT_GT(qAlpha(image.pixel(50, 40)), 0);
}

TEST(AppIcon, WindowIconHasSeveralSizes)
{
    const QIcon icon = ui::AppIcon::Icon();
    EXPECT_FALSE(icon.isNull());

    for (const int size : { 16, 32, 64 })
    {
        const QPixmap pixmap = icon.pixmap(size, size);
        EXPECT_FALSE(pixmap.isNull()) << size;
    }
}

TEST(AppIcon, WritesAValidIco)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("test.ico"));
    ASSERT_TRUE(ui::AppIcon::WriteIco(path, IcoSizes));

    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray data = file.readAll();

    ASSERT_GE(data.size(), 6 + 16 * IcoSizes.size());
    EXPECT_EQ(Read16(data, 0), 0);      // reserved
    EXPECT_EQ(Read16(data, 2), 1);      // icon
    ASSERT_EQ(Read16(data, 4), IcoSizes.size());

    quint32 expectedOffset = 6 + 16 * static_cast<quint32>(IcoSizes.size());

    for (int i = 0; i < IcoSizes.size(); ++i)
    {
        const int entry = 6 + 16 * i;
        const int size = IcoSizes[i];
        EXPECT_EQ(static_cast<quint8>(data[entry]), size >= 256 ? 0 : size);
        EXPECT_EQ(static_cast<quint8>(data[entry + 1]), size >= 256 ? 0 : size);
        EXPECT_EQ(Read16(data, entry + 6), 32);      // bits per pixel

        const quint32 bytes = Read32(data, entry + 8);
        const quint32 offset = Read32(data, entry + 12);
        EXPECT_EQ(offset, expectedOffset) << size;
        EXPECT_GT(bytes, 0u);
        EXPECT_LE(offset + bytes, static_cast<quint32>(data.size()));
        expectedOffset += bytes;
    }
    EXPECT_EQ(expectedOffset, static_cast<quint32>(data.size()));
}

TEST(AppIcon, WriteIcoFailsForABadPath)
{
    EXPECT_FALSE(ui::AppIcon::WriteIco(QStringLiteral("Z:/no/such/folder/x.ico"), { 16 }));
}
