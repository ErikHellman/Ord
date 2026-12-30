// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "certificate_viewer.h"

#include <QFile>

#include <gtest/gtest.h>

using namespace ord;
using namespace Qt::StringLiterals;

namespace {

QByteArray content(const char* name) {
    QFile file(QStringLiteral(ORD_SAMPLES "/certificates/") + QLatin1String(name));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// "Belongs to", or the value of a name in a section
QString value(const CertificateText& text, const QString& section, const QString& name) {
    QString now;
    for (const QVariant& each : text.facts) {
        const QVariantMap fact = each.toMap();
        if (fact.contains(u"section"_s)) {
            now = fact.value(u"section"_s).toString();
        } else if (now == section && fact.value(u"name"_s) == name) {
            return fact.value(u"value"_s).toString();
        }
    }
    return {};
}

} // namespace

TEST(Certificates, SaysWhoseItIs) {
    const QByteArray bytes = content("sample.cer");
    EXPECT_TRUE(is_certificate(std::string_view(bytes.constData(), 100)));
    const auto text = read_certificate(bytes);
    ASSERT_TRUE(text);
    EXPECT_EQ(text->title, "test.example"_L1);
    EXPECT_TRUE(text->subtitle.contains(u"Signed by itself"));
    EXPECT_EQ(value(*text, u"Belongs to"_s, u"City"_s), u"Malmö"_s);
    EXPECT_EQ(value(*text, u"Belongs to"_s, u"Also for"_s), "test.example, www.test.example"_L1);
    EXPECT_EQ(value(*text, u"Issued by"_s, u"Organization"_s), "Ord Tests"_L1);
    EXPECT_EQ(value(*text, u"Details"_s, u"Key"_s), "Elliptic curve, 256 bits"_L1);
    EXPECT_EQ(value(*text, u"Fingerprints"_s, u"SHA-256"_s).size(), 95);
}

TEST(Certificates, AProvisioningProfile) {
    const auto text = read_certificate(content("sample.mobileprovision"));
    ASSERT_TRUE(text);
    EXPECT_EQ(text->title, "Sample Profile"_L1);
    EXPECT_EQ(value(*text, u"App"_s, u"Identifier"_s), "TEAM123456.example.app"_L1);
    EXPECT_EQ(value(*text, u"Team"_s, u"Name"_s), "Ord Tests"_L1);
    EXPECT_EQ(value(*text, u"Details"_s, u"Devices"_s), "3"_L1);
    EXPECT_EQ(value(*text, u"Entitlements"_s, u"get-task-allow"_s), "Yes"_L1);
    EXPECT_EQ(value(*text, u"Entitlements"_s, u"keychain-access-groups"_s), "a\nb"_L1);
    EXPECT_FALSE(value(*text, u"Certificates"_s, u"test.example"_s).isEmpty());
}

TEST(Certificates, OtherAndDamagedFilesAreNone) {
    EXPECT_FALSE(read_certificate({}));
    EXPECT_FALSE(read_certificate("text"));
    for (const char* name : {"sample.cer", "sample.mobileprovision"}) {
        const QByteArray whole = content(name);
        ASSERT_FALSE(whole.isEmpty());
        for (qsizetype size = 0; size < whole.size(); size += 97) {
            static_cast<void>(read_certificate(whole.first(size)));
        }
    }
}
